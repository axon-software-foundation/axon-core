#include "data_driver.h"
#include "external_data_process.h"
#include <map>
#include <mutex>
#include <cmath>
#include <regex>
#include <cstdlib>
#include <condition_variable>
#include <set>
namespace axon {
namespace {
using Value=AxonValue;
[[noreturn]] void fail(const std::string& s) {throw std::runtime_error("SqlError: duckdb: "+s);}
std::string text(const Value& v,const std::string& name) {
    if(v.kind!=Value::Kind::String||v.s.find('\0')!=std::string::npos) fail(name+" must be a string without NUL");
    return v.s;
}
double positive(const Value& v,const std::string& name,double max) {
    if(v.kind!=Value::Kind::Number||!std::isfinite(v.n)||v.n<=0||v.n>max) fail("invalid "+name);
    return v.n;
}
struct Config {std::string path=":memory:",memory="256MB",executable="axon-db-duckdb";bool readonly=false,create=true;unsigned threads=2;};
Config config(const Value& value) {
    if(value.kind!=Value::Kind::Dict) fail("configuration must be a dictionary");
    Config out;
    for(const auto& entry:value.dict) {
        const auto& key=entry.first;const auto& v=entry.second;
        if(key=="driver") {if(text(v,key)!="duckdb") fail("incorrect driver");}
        else if(key=="database") out.path=text(v,key);
        else if(key=="executable") {out.executable=text(v,key);if(out.executable.empty())fail("executable must not be empty");}
        else if(key=="name") (void)text(v,key);
        else if(key=="readonly"||key=="create") {
            if(v.kind!=Value::Kind::Bool) fail(key+" must be bool");
            if(key=="readonly") out.readonly=v.b;else out.create=v.b;
        } else if(key=="threads") {
            const double n=positive(v,key,1024);if(std::floor(n)!=n) fail("threads must be an integer");out.threads=static_cast<unsigned>(n);
        } else if(key=="memory_limit") {
            out.memory=text(v,key);
            static const std::regex pattern("^[1-9][0-9]*([.][0-9]+)?[ ]*(KB|MB|GB|TB)$");
            if(out.memory.size()>64||!std::regex_match(out.memory,pattern)) fail("memory_limit requires a positive KB/MB/GB/TB quantity");
        } else fail("unknown connection option "+key);
    }
    if(out.path.empty()||out.path.rfind("file:",0)==0) fail("database must be a path or :memory:");
    if(out.readonly&&out.path==":memory:") fail("readonly requires a database file");
    return out;
}
struct Limits {double timeout=30;size_t rows=10000,bytes=8*1024*1024;};
Limits limits(const Value* value) {
    Limits out;if(!value) return out;
    if(value->kind!=Value::Kind::Dict) fail("query options must be a dictionary");
    for(const auto& e:value->dict) {
        if(e.first=="timeout") out.timeout=positive(e.second,e.first,3600);
        else if(e.first=="max_rows"||e.first=="max_bytes") {
            double n=positive(e.second,e.first,e.first=="max_rows"?1000000:64*1024*1024);
            if(std::floor(n)!=n) fail(e.first+" must be an integer");
            if(e.first=="max_rows") out.rows=static_cast<size_t>(n);else out.bytes=static_cast<size_t>(n);
        } else fail("unknown query option "+e.first);
    }return out;
}
} // namespace
struct DuckdbDriver::Impl {
    struct Entry {std::shared_ptr<ExternalDataProcess> process;Value remote;};
    std::mutex mutex;
    std::map<std::string,std::shared_ptr<ExternalDataProcess>> processes;
    std::map<std::string,Entry> entries;
    std::set<std::string> opening;
    std::condition_variable changed;
    uint64_t next=0;
};
DuckdbDriver::DuckdbDriver():impl(std::make_unique<Impl>()) {}
DuckdbDriver::~DuckdbDriver()=default;
void DuckdbDriver::validate_config(const Value& value,bool explicit_fields) {
    if(explicit_fields&&(value.kind!=Value::Kind::Dict||!value.dict.count("driver")||!value.dict.count("database")))fail("flow configuration requires explicit driver and database fields");
    (void)config(value);
}
Value DuckdbDriver::call(const std::string& name,const std::vector<Value>& args,std::shared_ptr<const ExecutionControl> inherited,uintptr_t owner) {
    auto parent=inherited?*inherited:ExecutionControl();parent.check();
    if(name=="connect") {
        const auto cfg=config(args.at(0));std::string executable=cfg.executable;
        if(!args[0].dict.count("executable")){const char* configured=std::getenv("AXON_DUCKDB_ADAPTER");if(configured)executable=configured;}
        executable=resolve_data_executable(executable);
        std::shared_ptr<ExternalDataProcess> process;
        for(;;) {
            std::unique_lock<std::mutex> lock(impl->mutex);
            auto found=impl->processes.find(executable);
            if(found!=impl->processes.end()&&found->second&&found->second->alive()){process=found->second;break;}
            if(impl->opening.count(executable)){impl->changed.wait_for(lock,std::chrono::milliseconds(10));lock.unlock();parent.check();continue;}
            impl->opening.insert(executable);lock.unlock();
            try {process=std::make_shared<ExternalDataProcess>(executable,"duckdb",parent);}
            catch(...){lock.lock();impl->opening.erase(executable);impl->changed.notify_all();throw;}
            lock.lock();impl->processes[executable]=process;impl->opening.erase(executable);impl->changed.notify_all();break;
        }
        auto forwarded=args;forwarded[0].dict.erase("executable");
        auto remote=process->call("connect",forwarded,owner,parent.child(30,"SQL connection"));
        try {std::lock_guard<std::mutex> lock(impl->mutex);const auto token=std::to_string(++impl->next);impl->entries.emplace(token,Impl::Entry{process,remote});return Value::from(token);}
        catch(...){try{process->call("close",{remote},owner,ExecutionControl().child(2,"SQL cleanup"));}catch(...){}throw;}
    }
    Impl::Entry entry;
    {std::lock_guard<std::mutex> lock(impl->mutex);auto it=impl->entries.find(args.at(0).s);if(it==impl->entries.end()){if(name=="is_open"||name=="close")return Value::from(false);fail("connection is closed");}entry=it->second;}
    if(!entry.process->alive()) {
        if(name=="is_open")return Value::from(false);
        if(name=="close"){std::lock_guard<std::mutex> lock(impl->mutex);impl->entries.erase(args[0].s);return Value::from(true);}
        fail("external adapter exited; connection is closed; reconnect explicitly");
    }
    const bool query=name=="query"||name=="execute",script=name=="script";
    auto bound=limits(query&&args.size()==4?&args[3]:(script&&args.size()==3?&args[2]:nullptr));
    auto forwarded=args;forwarded[0]=entry.remote;
    auto result=entry.process->call(name,forwarded,owner,parent.child(bound.timeout,"SQL request"));
    if(name=="close"&&result.b){std::lock_guard<std::mutex> lock(impl->mutex);impl->entries.erase(args[0].s);}
    return result;
}
void DuckdbDriver::release_owner(uintptr_t owner) noexcept {
    try {
        std::vector<std::shared_ptr<ExternalDataProcess>> processes;
        {std::lock_guard<std::mutex> lock(impl->mutex);for(const auto& item:impl->processes)processes.push_back(item.second);}
        for(auto& process:processes)if(process&&process->alive())try{process->call("release_owner",{},owner,ExecutionControl().child(30,"SQL owner cleanup"));}catch(...){}
    }catch(...){}
}
} // namespace axon
