#include "sql_client.h"
#include "data_driver.h"
#include <map>
#include <set>
#include <mutex>
#include <functional>

namespace axon {
namespace {
using Value=AxonValue;
[[noreturn]] void fail(const std::string& message) {throw std::runtime_error("SqlError: "+message);}
struct DriverDefinition {
    std::function<std::unique_ptr<DataDriver>()> create;
    void (*validate)(const Value&,bool);
};
const std::map<std::string,DriverDefinition>& driver_definitions() {
    static const std::map<std::string,DriverDefinition> definitions={
        {"sqlite",{[]{return std::make_unique<SqliteDriver>();},&SqliteDriver::validate_config}},
        {"duckdb",{[]{return std::make_unique<DuckdbDriver>();},&DuckdbDriver::validate_config}},
        {"postgresql",{[]{return std::make_unique<PostgresqlDriver>();},&PostgresqlDriver::validate_config}},
        {"mongodb",{[]{return std::make_unique<MongodbDriver>();},&MongodbDriver::validate_config}}
    };
    return definitions;
}
std::string driver_name(const Value& config) {
    if(config.kind!=Value::Kind::Dict) fail("configuration must be a dictionary");
    auto it=config.dict.find("driver");
    if(it==config.dict.end()) return "sqlite";
    if(it->second.kind!=Value::Kind::String) fail("driver must be a string");
    const auto& name=it->second.s;
    if(!driver_definitions().count(name)) fail("driver is not implemented; supported drivers: sqlite, duckdb, postgresql, mongodb");
    return name;
}
Value object() {Value v;v.kind=Value::Kind::Dict;return v;}
}
struct SqlRuntime::Impl {
    struct Entry {std::string driver,name;Value native;};
    std::mutex mutex;
    std::map<std::string,std::unique_ptr<DataDriver>> drivers;
    std::map<std::string,Entry> entries;
    std::map<std::string,std::string> names;
    std::set<std::string> pending;
    size_t opening=0;
    uint64_t next=0;
    const std::string prefix=std::to_string(reinterpret_cast<uintptr_t>(this))+":"+
        std::to_string(ExecutionControl::Clock::now().time_since_epoch().count())+":";
    Impl() {for(const auto& entry:driver_definitions())drivers.emplace(entry.first,entry.second.create());}
    Value handle(const std::string& token,const Entry& entry) {
        Value out=object();out.dict["__axon_sql_connection__"]=Value::from(token);
        out.dict["driver"]=Value::from(entry.driver);out.dict["name"]=Value::from(entry.name);return out;
    }
    std::string token(const Value& handle) {
        if(handle.kind!=Value::Kind::Dict) fail("expected a connection handle");
        auto it=handle.dict.find("__axon_sql_connection__");
        if(it==handle.dict.end()||it->second.kind!=Value::Kind::String) fail("invalid connection handle");
        const auto& token=it->second.s;
        if(token.rfind(prefix,0)!=0) fail("connection belongs to another runtime or is invalid");
        auto suffix=token.substr(prefix.size());
        if(suffix.empty()||suffix.size()>20||suffix.find_first_not_of("0123456789")!=std::string::npos) fail("invalid connection handle");
        try {const auto id=std::stoull(suffix);if(!id||id>next||std::to_string(id)!=suffix) fail("invalid connection handle");}
        catch(const std::out_of_range&) {fail("invalid connection handle");}
        return token;
    }
};
SqlRuntime::SqlRuntime():impl(std::make_unique<Impl>()) {}
SqlRuntime::~SqlRuntime()=default;
void SqlRuntime::validate_config(const Value& config,bool explicit_fields) {
    if(config.kind==Value::Kind::Database) {
        if(!config.declaration) fail("invalid database declaration");
        Value attributes=object();attributes.dict=config.declaration->attributes;
        validate_config(attributes,explicit_fields);return;
    }
    if(explicit_fields&&(config.kind!=Value::Kind::Dict||!config.dict.count("driver")||!config.dict.count("database")))
        fail("flow configuration requires explicit driver and database fields");
    driver_definitions().at(driver_name(config)).validate(config,explicit_fields);
}
Value SqlRuntime::call(const std::string& name,const std::vector<Value>& args,
                      std::shared_ptr<const ExecutionControl> control,uintptr_t owner) {
    if(control) control->check();
    if((name=="connect"||name=="validate")&&args.size()==1&&args[0].kind==Value::Kind::Database) {
        if(!args[0].declaration) fail("invalid database declaration");
        Value attributes=object();attributes.dict=args[0].declaration->attributes;
        return call(name,{std::move(attributes)},std::move(control),owner);
    }
    if(name=="validate") {
        if(args.size()!=1) fail("validate requires one configuration dictionary");
        validate_config(args[0]);return Value::from(true);
    }
    if(name=="connect") {
        if(args.size()!=1||args[0].kind!=Value::Kind::Dict) fail("connect requires one configuration dictionary");
        validate_config(args[0]);const auto driver=driver_name(args[0]);
        std::string label;auto found=args[0].dict.find("name");if(found!=args[0].dict.end()) label=found->second.s;
        struct Reservation {
            Impl& state;std::string name;bool active=true;
            Reservation(Impl& s,const std::string& n):state(s),name(n) {
                std::lock_guard<std::mutex> lock(state.mutex);
                if(!name.empty()&&(state.names.count(name)||state.pending.count(name))) fail("connection name already in use");
                if(state.entries.size()+state.opening>=1024) fail("connection registry limit exceeded");
                if(!name.empty()) state.pending.insert(name);
                ++state.opening;
            }
            void complete() {if(!name.empty()) state.pending.erase(name);--state.opening;active=false;}
            ~Reservation() {if(active) {std::lock_guard<std::mutex> lock(state.mutex);complete();}}
        } reservation(*impl,label);
        Value cfg=args[0];cfg.dict.erase("name");
        auto& backend=*impl->drivers.at(driver);
        Value native=backend.call("connect",{cfg},control,owner);
        try {
            std::lock_guard<std::mutex> lock(impl->mutex);
            const auto token=impl->prefix+std::to_string(++impl->next);
            Impl::Entry entry{driver,label,native};Value handle=impl->handle(token,entry);
            impl->entries.emplace(token,std::move(entry));
            try {if(!label.empty()) impl->names.emplace(label,token);}
            catch(...) {impl->entries.erase(token);throw;}
            reservation.complete();return handle;
        } catch(...) {try {backend.call("close",{native},nullptr,owner);}catch(...) {}throw;}
    }
    if(name=="connection") {
        if(args.size()!=1||args[0].kind!=Value::Kind::String) fail("connection requires a name");
        std::lock_guard<std::mutex> lock(impl->mutex);auto it=impl->names.find(args[0].s);
        if(it==impl->names.end()) fail("unknown connection name");
        return impl->handle(it->second,impl->entries.at(it->second));
    }
    static const std::map<std::string,std::pair<size_t,size_t>> document_calls={
        {"find",{2,4}},{"find_one",{2,4}},{"insert_one",{3,4}},
        {"update_one",{4,5}},{"replace_one",{4,5}},{"delete_one",{3,4}},
        {"aggregate",{3,4}},{"create_index",{3,4}},{"list_indexes",{2,3}},{"drop_index",{3,4}},{"bulk_write",{3,4}}
    };
    const auto document=document_calls.find(name);
    const bool is_document=document!=document_calls.end();
    if(is_document && (args.size()<document->second.first || args.size()>document->second.second))
        throw std::runtime_error("DataError: db->"+name+": invalid argument count");
    const bool query=name=="query"||name=="execute",script=name=="script";
    const bool tx=name=="begin"||name=="commit"||name=="rollback";
    if(!is_document&&!query&&!script&&!tx&&name!="close"&&name!="is_open"&&name!="capabilities") fail("unknown function "+name);
    if((query&&(args.size()<2||args.size()>4))||(script&&(args.size()<2||args.size()>3))||(!is_document&&!query&&!script&&args.size()!=1))
        fail("invalid argument count for "+name);
    Impl::Entry entry;std::string token;
    try {
        std::lock_guard<std::mutex> lock(impl->mutex);token=impl->token(args[0]);auto it=impl->entries.find(token);
        if(it==impl->entries.end()) {if(name=="is_open"||name=="close") return Value::from(false);fail("connection is closed");}
        entry=it->second;
    } catch(const std::runtime_error& error) {
        const std::string message=error.what();
        if(is_document && message.rfind("SqlError: ",0)==0)
            throw std::runtime_error("DataError: "+message.substr(10));
        throw;
    }
    if(name=="capabilities") {
        Value out=object();out.dict["driver"]=Value::from(entry.driver);
        const auto caps=impl->drivers.at(entry.driver)->capabilities();
        out.dict["execution"]=Value::from(std::string(impl->drivers.at(entry.driver)->execution_mode()));
        out.dict["sql"]=Value::from(caps.sql);out.dict["transactions"]=Value::from(caps.transactions);
        if(entry.driver=="mongodb")
            out.dict["transactions"]=impl->drivers.at(entry.driver)->call("transaction_supported",{entry.native},control,owner);
        out.dict["bound_parameters"]=Value::from(caps.bound_parameters);out.dict["query_limits"]=Value::from(caps.query_limits);
        out.dict["cancellation"]=Value::from(caps.cancellation);out.dict["parquet"]=Value::from(caps.parquet);
        out.dict["savepoints"]=Value::from(caps.savepoints);
        out.dict["documents"]=Value::from(caps.documents);out.dict["aggregation"]=Value::from(caps.aggregation);
        out.dict["bulk_write"]=Value::from(caps.bulk_write);out.dict["indexes"]=Value::from(caps.indexes);
        if(entry.driver=="mongodb")
            out.dict["bulk_write"]=impl->drivers.at(entry.driver)->call("bulk_supported",{entry.native},control,owner);
        out.dict["canonical_ejson"]=Value::from(caps.canonical_ejson);out.dict["change_streams"]=Value::from(caps.change_streams);
        return out;
    }
    if(is_document && !impl->drivers.at(entry.driver)->capabilities().documents)
        throw std::runtime_error("DataError: document operation is not supported by driver "+entry.driver);
    if(name=="bulk_write" && !impl->drivers.at(entry.driver)->capabilities().bulk_write)
        throw std::runtime_error("DataError: bulk_write is not supported by driver "+entry.driver);
    auto forwarded=args;forwarded[0]=entry.native;
    Value result=impl->drivers.at(entry.driver)->call(name,forwarded,control,owner);
    if(name=="close"&&result.b) {
        std::lock_guard<std::mutex> lock(impl->mutex);
        if(!entry.name.empty()) {auto it=impl->names.find(entry.name);if(it!=impl->names.end()&&it->second==token) impl->names.erase(it);}
        impl->entries.erase(token);
    }
    return result;
}
void SqlRuntime::release_owner(uintptr_t owner) noexcept {
    for(auto& item:impl->drivers) item.second->release_owner(owner);
}
} // namespace axon
