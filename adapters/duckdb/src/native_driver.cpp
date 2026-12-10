#include "native_driver.h"
#include <duckdb.h>
#include <duckdb_static_extension.h>
#include <map>
#include <set>
#include <mutex>
#include <condition_variable>
#include <filesystem>
#include <cmath>
#include <regex>
#include <cstring>
#include <functional>

extern "C" int32_t duckdb_extension_core_functions_describe(duckdb_extension_descriptor*);
extern "C" int32_t duckdb_extension_parquet_describe(duckdb_extension_descriptor*);
extern "C" int32_t duckdb_extension_json_describe(duckdb_extension_descriptor*);
namespace axon {
namespace {
using Value=AxonValue;
[[noreturn]] void fail(const std::string& s) {throw std::runtime_error("SqlError: duckdb: "+s);}
Value object() {Value v;v.kind=Value::Kind::Dict;return v;}
Value array() {Value v;v.kind=Value::Kind::List;return v;}
std::string text(const Value& v,const std::string& name) {
    if(v.kind!=Value::Kind::String||v.s.find('\0')!=std::string::npos) fail(name+" must be a string without NUL");
    return v.s;
}
double positive(const Value& v,const std::string& name,double max) {
    if(v.kind!=Value::Kind::Number||!std::isfinite(v.n)||v.n<=0||v.n>max) fail("invalid "+name);
    return v.n;
}
struct Config {std::string path=":memory:",memory="256MB";bool readonly=false,create=true;unsigned threads=2;};
Config config(const Value& value) {
    if(value.kind!=Value::Kind::Dict) fail("configuration must be a dictionary");
    Config out;
    for(const auto& entry:value.dict) {
        const auto& key=entry.first;const auto& v=entry.second;
        if(key=="driver") {if(text(v,key)!="duckdb") fail("incorrect driver");}
        else if(key=="database") out.path=text(v,key);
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
struct Result {duckdb_result value{};~Result(){duckdb_destroy_result(&value);}};
struct Prepared {duckdb_prepared_statement value=nullptr;~Prepared(){duckdb_destroy_prepare(&value);}};
struct Extracted {duckdb_extracted_statements value=nullptr;~Extracted(){duckdb_destroy_extracted(&value);}};
struct Chunk {duckdb_data_chunk value=nullptr;~Chunk(){duckdb_destroy_data_chunk(&value);}};
struct Settings {duckdb_config value=nullptr;Settings(){if(duckdb_create_config(&value)!=DuckDBSuccess) fail("cannot create configuration");}~Settings(){duckdb_destroy_config(&value);}
    void set(const char* name,const std::string& value_) {if(duckdb_set_config(value,name,value_.c_str())!=DuckDBSuccess) fail(std::string("invalid configuration ")+name);}};
struct Connection {
    std::timed_mutex mutex;duckdb_database database=nullptr;duckdb_connection value=nullptr;uintptr_t owner=0;
    ~Connection(){if(value)duckdb_disconnect(&value);if(database)duckdb_close(&database);}
};
// DuckDB's interrupt API is explicitly callable from another thread. Join before
// releasing the connection lock, so a late interrupt cannot affect the next call.
struct InterruptGuard {
    duckdb_connection connection;ExecutionControl control;std::mutex mutex;std::condition_variable changed;bool done=false;std::thread watcher;
    InterruptGuard(duckdb_connection c,const ExecutionControl& ctl):connection(c),control(ctl),watcher([this]{
        std::unique_lock<std::mutex> lock(mutex);
        while(!changed.wait_for(lock,std::chrono::milliseconds(5),[this]{return done;})) {
            try {control.check();}catch(...) {duckdb_interrupt(connection);return;}
        }
    }) {}
    ~InterruptGuard() {{std::lock_guard<std::mutex> lock(mutex);done=true;}changed.notify_one();watcher.join();}
};
std::string unsigned_integer(uint64_t hi,uint64_t lo) {
    if(!hi) return std::to_string(lo);
    uint32_t words[4]={static_cast<uint32_t>(hi>>32),static_cast<uint32_t>(hi),static_cast<uint32_t>(lo>>32),static_cast<uint32_t>(lo)};
    std::string out;
    while(words[0]||words[1]||words[2]||words[3]) {
        uint64_t remainder=0;for(auto& word:words) {uint64_t current=(remainder<<32)|word;word=static_cast<uint32_t>(current/10);remainder=current%10;}
        out.push_back(static_cast<char>('0'+remainder));
    }return std::string(out.rbegin(),out.rend());
}
std::string huge(duckdb_hugeint value) {
    bool negative=value.upper<0;uint64_t hi=static_cast<uint64_t>(value.upper),lo=value.lower;
    if(negative) {lo=~lo+1;hi=~hi+(lo==0?1:0);}
    return (negative?"-":"")+unsigned_integer(hi,lo);
}
Value integer(const std::string& str) {
    if(str.size()<16||(str.size()==16&&str[0]=='-')) return Value::from(std::stod(str));
    if(str.size()<=17) {double n=std::stod(str);if(std::abs(n)<=9007199254740991.0) return Value::from(n);}
    return Value::from(str);
}
void bind(duckdb_prepared_statement stmt,const Value& params) {
    if(params.kind!=Value::Kind::List&&params.kind!=Value::Kind::Dict) fail("parameters must be a list or dictionary");
    const auto count=duckdb_nparams(stmt);std::set<std::string> used;
    if(count>10000) fail("parameter limit exceeded");
    if(params.kind==Value::Kind::List&&params.list.size()!=count) fail("parameter count mismatch");
    for(idx_t i=1;i<=count;++i) {
        const Value* value=nullptr;
        if(params.kind==Value::Kind::List) value=&params.list[static_cast<size_t>(i-1)];
        else {
            char* raw=const_cast<char*>(duckdb_parameter_name(stmt,i));
            if(!raw) fail("cannot read parameter name");
            std::string key=raw;duckdb_free(raw);auto it=params.dict.find(key);
            if(it==params.dict.end()) {key="$"+key;it=params.dict.find(key);}
            if(it==params.dict.end()) fail("missing parameter "+key);
            used.insert(key);value=&it->second;
        }
        duckdb_state state=DuckDBError;
        switch(value->kind) {
            case Value::Kind::Null:state=duckdb_bind_null(stmt,i);break;
            case Value::Kind::Bool:state=duckdb_bind_boolean(stmt,i,value->b);break;
            case Value::Kind::Number:
                if(!std::isfinite(value->n)) fail("non-finite SQL number");
                if(std::floor(value->n)==value->n&&std::abs(value->n)<=9007199254740991.0) state=duckdb_bind_int64(stmt,i,static_cast<int64_t>(value->n));
                else state=duckdb_bind_double(stmt,i,value->n);
                break;
            case Value::Kind::String:state=duckdb_bind_varchar_length(stmt,i,value->s.data(),value->s.size());break;
            case Value::Kind::Bytes:state=duckdb_bind_blob(stmt,i,value->bytes.empty()?"":reinterpret_cast<const char*>(value->bytes.data()),value->bytes.size());break;
            default:fail("SQL parameters must be scalar values or bytes");
        }
        if(state!=DuckDBSuccess) fail("cannot bind parameter");
    }
    if(params.kind==Value::Kind::Dict&&used.size()!=params.dict.size()) fail("unused named parameter");
}
void consume(size_t& bytes,size_t count,size_t max) {if(bytes>max||count>max-bytes) fail("result byte limit exceeded");bytes+=count;}
Value cell(duckdb_vector vector,duckdb_type type,idx_t row,size_t& bytes,size_t max) {
    auto* valid=duckdb_vector_get_validity(vector);if(valid&&!duckdb_validity_row_is_valid(valid,row)) return Value();
    void* data=duckdb_vector_get_data(vector);Value out;
    switch(type) {
        case DUCKDB_TYPE_BOOLEAN:consume(bytes,1,max);return Value::from(static_cast<bool*>(data)[row]);
        case DUCKDB_TYPE_TINYINT:consume(bytes,8,max);return integer(std::to_string(static_cast<int8_t*>(data)[row]));
        case DUCKDB_TYPE_SMALLINT:consume(bytes,8,max);return integer(std::to_string(static_cast<int16_t*>(data)[row]));
        case DUCKDB_TYPE_INTEGER:consume(bytes,8,max);return integer(std::to_string(static_cast<int32_t*>(data)[row]));
        case DUCKDB_TYPE_BIGINT:consume(bytes,8,max);return integer(std::to_string(static_cast<int64_t*>(data)[row]));
        case DUCKDB_TYPE_UTINYINT:consume(bytes,8,max);return integer(std::to_string(static_cast<uint8_t*>(data)[row]));
        case DUCKDB_TYPE_USMALLINT:consume(bytes,8,max);return integer(std::to_string(static_cast<uint16_t*>(data)[row]));
        case DUCKDB_TYPE_UINTEGER:consume(bytes,8,max);return integer(std::to_string(static_cast<uint32_t*>(data)[row]));
        case DUCKDB_TYPE_UBIGINT:consume(bytes,8,max);return integer(std::to_string(static_cast<uint64_t*>(data)[row]));
        case DUCKDB_TYPE_HUGEINT:consume(bytes,16,max);return integer(huge(static_cast<duckdb_hugeint*>(data)[row]));
        case DUCKDB_TYPE_UHUGEINT: {consume(bytes,16,max);auto n=static_cast<duckdb_uhugeint*>(data)[row];return integer(unsigned_integer(n.upper,n.lower));}
        case DUCKDB_TYPE_DECIMAL: {
            duckdb_logical_type logical=duckdb_vector_get_column_type(vector);
            const auto scale=duckdb_decimal_scale(logical);const auto physical=duckdb_decimal_internal_type(logical);
            duckdb_destroy_logical_type(&logical);std::string number;
            if(physical==DUCKDB_TYPE_SMALLINT)number=std::to_string(static_cast<int16_t*>(data)[row]);
            else if(physical==DUCKDB_TYPE_INTEGER)number=std::to_string(static_cast<int32_t*>(data)[row]);
            else if(physical==DUCKDB_TYPE_BIGINT)number=std::to_string(static_cast<int64_t*>(data)[row]);
            else if(physical==DUCKDB_TYPE_HUGEINT)number=huge(static_cast<duckdb_hugeint*>(data)[row]);
            else fail("unsupported decimal storage");
            const bool negative=number[0]=='-';if(negative)number.erase(0,1);
            if(scale) {if(number.size()<=scale)number.insert(0,static_cast<size_t>(scale)+1-number.size(),'0');number.insert(number.size()-scale,1,'.');}
            if(negative)number.insert(0,1,'-');
            consume(bytes,number.size(),max);return Value::from(number);
        }
        case DUCKDB_TYPE_FLOAT:consume(bytes,4,max);out=Value::from(static_cast<double>(static_cast<float*>(data)[row]));break;
        case DUCKDB_TYPE_DOUBLE:consume(bytes,8,max);out=Value::from(static_cast<double*>(data)[row]);break;
        case DUCKDB_TYPE_VARCHAR:case DUCKDB_TYPE_BLOB: {
            auto& str=static_cast<duckdb_string_t*>(data)[row];const auto length=duckdb_string_t_length(str);consume(bytes,length,max);
            const auto* raw=duckdb_string_t_data(&str);
            if(type==DUCKDB_TYPE_VARCHAR) return Value::from(std::string(raw,length));
            out.kind=Value::Kind::Bytes;if(length)out.bytes.assign(reinterpret_cast<const uint8_t*>(raw),reinterpret_cast<const uint8_t*>(raw)+length);return out;
        }
        default:fail("unsupported result type; CAST to VARCHAR or to_json explicitly");
    }
    if(!std::isfinite(out.n)) fail("non-finite SQL result");
    return out;
}
Value execute(Connection& connection,duckdb_prepared_statement stmt,const Value& params,
              ExecutionControl& control,const Limits& bound,size_t& bytes,size_t& rows) {
    bind(stmt,params);Result result;
    auto state=duckdb_execute_prepared(stmt,&result.value);control.check();
    if(state!=DuckDBSuccess) fail(duckdb_result_error(&result.value)?duckdb_result_error(&result.value):"query failed");
    Value out=object(),columns=array(),data=array();std::set<std::string> names;
    const bool records=duckdb_result_return_type(result.value)==DUCKDB_RESULT_TYPE_QUERY_RESULT;
    const idx_t count=records?duckdb_column_count(&result.value):0;
    for(idx_t i=0;i<count;++i) {
        std::string name=duckdb_column_name(&result.value,i);if(!names.insert(name).second) fail("duplicate result column; use SQL aliases");
        consume(bytes,name.size(),bound.bytes);columns.list.push_back(Value::from(name));
    }
    for(;;) {
        control.check();Chunk chunk;chunk.value=duckdb_fetch_chunk(result.value);
        if(!chunk.value) break;
        const auto size=duckdb_data_chunk_get_size(chunk.value);
        if(!records) continue;
        for(idx_t row=0;row<size;++row) {
            control.check();if(rows>=bound.rows) fail("result row limit exceeded");++rows;Value record=object();
            for(idx_t col=0;col<count;++col) {
                const auto& key=columns.list[static_cast<size_t>(col)].s;consume(bytes,key.size(),bound.bytes);
                auto vector=duckdb_data_chunk_get_vector(chunk.value,col);
                record.dict[key]=cell(vector,duckdb_column_type(&result.value,col),row,bytes,bound.bytes);
            }data.list.push_back(std::move(record));
        }
    }
    control.check();if(duckdb_result_error(&result.value)) fail(duckdb_result_error(&result.value));
    out.dict["rows"]=std::move(data);out.dict["columns"]=std::move(columns);
    out.dict["changes"]=integer(std::to_string(duckdb_rows_changed(&result.value)));
    out.dict["last_insert_id"]=Value(); // DuckDB has no SQLite-style connection rowid.
    out.dict["in_transaction"]=Value::from(connection.owner!=0);return out;
}
} // namespace
struct NativeDuckdbDriver::Impl {
    std::mutex mutex,open_mutex;std::map<std::string,std::shared_ptr<Connection>> connections;uint64_t next=0;
    duckdb_instance_cache cache=duckdb_create_instance_cache();
    ~Impl(){connections.clear();duckdb_destroy_instance_cache(&cache);}
};
NativeDuckdbDriver::NativeDuckdbDriver():impl(std::make_unique<Impl>()) {
    static std::once_flag once;std::call_once(once,[]{
        if(duckdb_register_static_extension(duckdb_extension_core_functions_describe)||duckdb_register_static_extension(duckdb_extension_parquet_describe)||duckdb_register_static_extension(duckdb_extension_json_describe)) fail("cannot register bundled extensions");
    });
}
NativeDuckdbDriver::~NativeDuckdbDriver()=default;
void NativeDuckdbDriver::validate_config(const Value& value,bool explicit_fields) {
    if(explicit_fields&&(value.kind!=Value::Kind::Dict||!value.dict.count("driver")||!value.dict.count("database"))) fail("flow configuration requires explicit driver and database fields");
    (void)config(value);
}
Value NativeDuckdbDriver::call(const std::string& name,const std::vector<Value>& args,std::shared_ptr<const ExecutionControl> inherited,uintptr_t owner) {
    ExecutionControl parent=inherited?*inherited:ExecutionControl();parent.check();
    if(name=="connect") {
        if(args.size()!=1) fail("connect requires one configuration dictionary");
        const auto cfg=config(args[0]);
        auto conn=std::make_shared<Connection>();Settings settings;
        settings.set("threads",std::to_string(cfg.threads));settings.set("memory_limit",cfg.memory);
        settings.set("access_mode",cfg.readonly?"READ_ONLY":"READ_WRITE");
        settings.set("autoinstall_known_extensions","false");settings.set("autoload_known_extensions","false");
        char* error=nullptr;duckdb_state state;
        {
            std::lock_guard<std::mutex> lock(impl->open_mutex);
            if(cfg.path!=":memory:"&&!cfg.create) {
                std::error_code ec;const bool exists=std::filesystem::exists(std::filesystem::u8path(cfg.path),ec);
                if(ec) fail("cannot inspect database path: "+ec.message());
                if(!exists) fail("database does not exist and create is false");
            }
            state=cfg.path==":memory:"?duckdb_open_ext(nullptr,&conn->database,settings.value,&error):duckdb_get_or_create_from_cache(impl->cache,cfg.path.c_str(),&conn->database,settings.value,&error);
        }
        std::string message=error?error:"cannot open database";if(error)duckdb_free(error);
        if(state!=DuckDBSuccess) fail(message);
        if(duckdb_connect(conn->database,&conn->value)!=DuckDBSuccess) fail("cannot create connection");
        {Result loaded;if(duckdb_query(conn->value,"LOAD core_functions; LOAD parquet; LOAD json;",&loaded.value)!=DuckDBSuccess) fail(duckdb_result_error(&loaded.value));}
        parent.check();std::lock_guard<std::mutex> lock(impl->mutex);const auto token=std::to_string(++impl->next);impl->connections[token]=conn;return Value::from(token);
    }
    std::shared_ptr<Connection> conn;
    {std::lock_guard<std::mutex> lock(impl->mutex);auto it=impl->connections.find(args.at(0).s);if(it==impl->connections.end()) {if(name=="is_open"||name=="close")return Value::from(false);fail("connection is closed");}conn=it->second;}
    const bool query=name=="query"||name=="execute",script=name=="script",tx=name=="begin"||name=="commit"||name=="rollback";
    auto bound=limits(query&&args.size()==4?&args[3]:(script&&args.size()==3?&args[2]:nullptr));auto control=parent.child(bound.timeout,"SQL request");
    std::unique_lock<std::timed_mutex> lock(conn->mutex,std::defer_lock);while(!lock.try_lock_for(std::chrono::milliseconds(10)))control.check();control.check();
    if(name=="is_open")return Value::from(conn->value!=nullptr);
    if(!conn->value) {if(name=="close")return Value::from(false);fail("connection is closed");}
    if(conn->owner&&conn->owner!=owner)fail("transaction is owned by another parallel branch");
    if(name=="close") {duckdb_disconnect(&conn->value);duckdb_close(&conn->database);conn->owner=0;std::lock_guard<std::mutex> registry(impl->mutex);impl->connections.erase(args[0].s);return Value::from(true);}
    if(!query&&!script&&!tx)fail("unknown function "+name);
    const std::string code=tx?(name=="begin"?"BEGIN TRANSACTION":name=="commit"?"COMMIT":"ROLLBACK"):text(args[1],"SQL statement");
    if(code.empty()||code.size()>1024*1024)fail("SQL statement must contain 1 through 1048576 bytes");
    InterruptGuard interrupt(conn->value,control);Extracted extracted;
    const auto count=duckdb_extract_statements(conn->value,code.c_str(),&extracted.value);control.check();
    const auto* extraction_error=duckdb_extract_statements_error(extracted.value);if(extraction_error&&*extraction_error)fail(extraction_error);
    if(!count)fail("SQL contains no statement");
    if(!script&&count!=1)fail("query/execute accepts one statement; use script for multiple statements");
    Value results=array(),params=query&&args.size()>=3?args[2]:array();size_t bytes=0,rows=0;
    for(idx_t i=0;i<count;++i) {
        control.check();Prepared stmt;
        if(duckdb_prepare_extracted_statement(conn->value,extracted.value,i,&stmt.value)!=DuckDBSuccess) {control.check();fail(duckdb_prepare_error(stmt.value));}
        if(!tx&&duckdb_prepared_statement_type(stmt.value)==DUCKDB_STATEMENT_TYPE_TRANSACTION) fail("use begin/commit/rollback methods for DuckDB transaction control");
        Value result=execute(*conn,stmt.value,script?array():params,control,bound,bytes,rows);
        if(tx) {conn->owner=name=="begin"?owner:0;result.dict["in_transaction"]=Value::from(conn->owner!=0);}
        results.list.push_back(std::move(result));
    }
    if(tx)return Value::from(true);
    if(script)return results;
    Value result=std::move(results.list.back());return name=="query"?std::move(result.dict.at("rows")):result;
}
void NativeDuckdbDriver::release_owner(uintptr_t owner) noexcept {
    try {
        std::vector<std::shared_ptr<Connection>> all;{std::lock_guard<std::mutex> lock(impl->mutex);for(auto& item:impl->connections)all.push_back(item.second);}
        for(auto& conn:all) {std::lock_guard<std::timed_mutex> lock(conn->mutex);if(conn->value&&conn->owner==owner) {Result result;duckdb_query(conn->value,"ROLLBACK",&result.value);conn->owner=0;}}
    }catch(...) {}
}
} // namespace axon
