#include "sql_client.h"
#include <iostream>
#include <functional>
#include <filesystem>
#include <thread>
using axon::AxonValue;
using axon::SqlRuntime;
static AxonValue s(const std::string& v){return AxonValue::from(v);}
static AxonValue n(double v){return AxonValue::from(v);}
static AxonValue obj(){AxonValue v;v.kind=AxonValue::Kind::Dict;return v;}
static AxonValue list(std::initializer_list<AxonValue> items){AxonValue v;v.kind=AxonValue::Kind::List;v.list=items;return v;}
static AxonValue cfg(){auto v=obj();v.dict["driver"]=s("duckdb");return v;}
static void require(bool ok,const std::string& text){if(!ok)throw std::runtime_error(text);}
static void error(const std::function<void()>& f,const std::string& message="SqlError:"){try{f();}catch(const std::exception& e){require(std::string(e.what()).find(message)!=std::string::npos,e.what());return;}throw std::runtime_error("expected "+message);}
static std::string literal(const std::string& s_){std::string out="'";for(char c:s_){out+=c;if(c=='\'')out+='\'';}return out+"'";}
struct Folder {
    std::filesystem::path path=std::filesystem::temp_directory_path()/std::filesystem::u8path("axon duckdb ñ "+std::to_string(axon::ExecutionControl::Clock::now().time_since_epoch().count()));
    Folder(){require(std::filesystem::create_directory(path),"create directory");}
    ~Folder(){std::error_code ec;std::filesystem::remove_all(path,ec);}
};
int main(){int passed=0,failed=0;auto test=[&](const char* name,const std::function<void()>& f){try{f();++passed;std::cout<<"PASS "<<name<<'\n';}catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<'\n';}};
    test("common registry, names and driver capabilities",[]{
        SqlRuntime rt;auto c=cfg();c.dict["name"]=s("same");auto db=rt.call("connect",{c},nullptr,1);
        require(db.dict.at("driver").s=="duckdb","driver metadata");
        auto cap=rt.call("capabilities",{db},nullptr,1);require(cap.dict.at("parquet").b&&!cap.dict.at("savepoints").b,"capabilities");
        auto other=obj();other.dict["name"]=s("same");error([&]{rt.call("connect",{other},nullptr,1);},"already in use");
        rt.call("close",{db},nullptr,1);require(!rt.call("is_open",{db},nullptr,1).b,"closed handle");
        require(!rt.call("close",{db},nullptr,1).b,"repeated close");
        auto sqlite=rt.call("connect",{other},nullptr,1);require(sqlite.dict.at("driver").s=="sqlite","cross-driver name reuse");
        SqlRuntime foreign;error([&]{foreign.call("query",{sqlite,s("SELECT 1")},nullptr,1);},"another runtime");
    });
    test("bound primitive values, binary and exact numeric output",[]{
        SqlRuntime rt;auto db=rt.call("connect",{cfg()},nullptr,1);AxonValue blob;blob.kind=AxonValue::Kind::Bytes;blob.bytes={0,255,1};
        auto rows=rt.call("query",{db,s("SELECT ? AS flag,? AS missing,? AS text,? AS binary,9223372036854775807::BIGINT AS large,170141183460469231731687303715884105727::HUGEINT AS huge,-1.2300::DECIMAL(18,4) AS money"),list({AxonValue::from(true),AxonValue(),s(std::string("a\0b",3)),blob})},nullptr,1);
        auto& row=rows.list[0].dict;require(row.at("flag").b&&row.at("missing").is_null(),"bool/null");
        require(row.at("text").s==std::string("a\0b",3)&&row.at("binary").bytes==blob.bytes,"length-bearing data");
        require(row.at("large").s=="9223372036854775807"&&row.at("huge").s=="170141183460469231731687303715884105727","integer precision");
        require(row.at("money").s=="-1.2300","decimal precision");
        error([&]{rt.call("query",{db,s("SELECT 'Infinity'::DOUBLE AS value")},nullptr,1);},"non-finite");
        error([&]{rt.call("query",{db,s("SELECT [1,2] AS value")},nullptr,1);},"CAST");
        require(rt.call("query",{db,s("SELECT to_json([1,2])::VARCHAR AS value")},nullptr,1).list[0].dict.at("value").s=="[1,2]","explicit JSON conversion");
    });
    test("parameter validation and injection isolation",[]{
        SqlRuntime rt;auto db=rt.call("connect",{cfg()},nullptr,1);auto params=obj();params.dict["needle"]=s("x'); DROP TABLE t; --");
        require(rt.call("query",{db,s("SELECT $needle AS value"),params},nullptr,1).list[0].dict.at("value").s==params.dict["needle"].s,"bound payload");
        error([&]{rt.call("query",{db,s("SELECT ?"),list({})},nullptr,1);},"parameter count");
        params.dict["unused"]=n(1);error([&]{rt.call("query",{db,s("SELECT $needle"),params},nullptr,1);},"unused named");
        error([&]{rt.call("query",{db,s("SELECT ?"),list({obj()})},nullptr,1);},"scalar");
    });
    test("statement extraction rejects batches before changes",[]{
        SqlRuntime rt;auto db=rt.call("connect",{cfg()},nullptr,1);auto results=rt.call("script",{db,s("CREATE TABLE t(value INTEGER); INSERT INTO t VALUES(1); SELECT * FROM t;")},nullptr,1);
        require(results.list.size()==3,"script results");
        error([&]{rt.call("execute",{db,s("DELETE FROM t; SELECT 1")},nullptr,1);},"one statement");
        require(rt.call("query",{db,s("SELECT count(*) AS total FROM t; -- comment")},nullptr,1).list[0].dict.at("total").n==1,"rejected batch changed rows");
        error([&]{rt.call("script",{db,s("BEGIN")},nullptr,1);},"transaction control");
        error([&]{rt.call("query",{db,s("SELECT 1 AS x,2 AS x")},nullptr,1);},"duplicate result");
    });
    test("transactions, branch ownership and unfinished-owner rollback",[]{
        SqlRuntime rt;auto db=rt.call("connect",{cfg()},nullptr,1);rt.call("execute",{db,s("CREATE TABLE t(value INTEGER UNIQUE)")},nullptr,1);
        rt.call("begin",{db},nullptr,1);auto inserted=rt.call("execute",{db,s("INSERT INTO t VALUES(1)")},nullptr,1);
        require(inserted.dict.at("changes").n==1&&inserted.dict.at("in_transaction").b&&inserted.dict.at("last_insert_id").is_null(),"metadata");
        error([&]{rt.call("query",{db,s("SELECT * FROM t")},nullptr,2);},"owned by another");
        rt.call("commit",{db},nullptr,1);rt.call("begin",{db},nullptr,2);rt.call("execute",{db,s("INSERT INTO t VALUES(2)")},nullptr,2);rt.release_owner(2);
        require(rt.call("query",{db,s("SELECT count(*) AS total FROM t")},nullptr,1).list[0].dict.at("total").n==1,"owner cleanup");
        rt.call("begin",{db},nullptr,1);error([&]{rt.call("execute",{db,s("INSERT INTO t VALUES(1)")},nullptr,1);});rt.call("rollback",{db},nullptr,1);
        require(rt.call("query",{db,s("SELECT 42 AS answer")},nullptr,1).list[0].dict.at("answer").n==42,"constraint recovery");
    });
    test("row and byte limits are catchable",[]{
        SqlRuntime rt;auto db=rt.call("connect",{cfg()},nullptr,1);auto opts=obj();opts.dict["max_rows"]=n(2);
        error([&]{rt.call("query",{db,s("SELECT * FROM range(5)"),list({}),opts},nullptr,1);},"row limit");
        opts=obj();opts.dict["max_bytes"]=n(8);error([&]{rt.call("query",{db,s("SELECT repeat('x',100) AS value"),list({}),opts},nullptr,1);},"byte limit");
        require(rt.call("query",{db,s("SELECT 1 AS answer")},nullptr,1).list.size()==1,"limit recovery");
    });
    test("request deadline, parent deadline and host cancellation",[]{
        SqlRuntime rt;auto db=rt.call("connect",{cfg()},nullptr,1);auto opts=obj();opts.dict["timeout"]=n(0.02);
        auto long_query=s("SELECT sum(sin(i::DOUBLE)) FROM range(1000000000) t(i)");
        error([&]{rt.call("query",{db,long_query,list({}),opts},nullptr,1);},"TimeoutError:");
        auto parent=std::make_shared<axon::ExecutionControl>(axon::ExecutionControl().child(0.02,"parent"));opts.dict["timeout"]=n(10);
        error([&]{rt.call("query",{db,long_query,list({}),opts},parent,1);},"parent");
        auto token=std::make_shared<std::atomic<bool>>(false);auto control=std::make_shared<axon::ExecutionControl>(token);
        std::thread cancel([&]{std::this_thread::sleep_for(std::chrono::milliseconds(20));token->store(true);});
        try{error([&]{rt.call("query",{db,long_query},control,1);},"CancelledError:");}catch(...){cancel.join();throw;}cancel.join();
        require(rt.call("query",{db,s("SELECT 42 AS answer")},nullptr,1).list[0].dict.at("answer").n==42,"interrupted connection recovery");
    });
    test("concurrent shared writes and independent memory databases",[]{
        SqlRuntime rt;auto db=rt.call("connect",{cfg()},nullptr,1);rt.call("execute",{db,s("CREATE TABLE t(value INTEGER)")},nullptr,1);
        std::exception_ptr failures[4];std::vector<std::thread> threads;
        for(int i=0;i<4;++i)threads.emplace_back([&,i]{try{for(int j=0;j<10;++j)rt.call("execute",{db,s("INSERT INTO t VALUES(?)"),list({n(i)})},nullptr,static_cast<uintptr_t>(i+1));}catch(...){failures[i]=std::current_exception();}});
        for(auto& thread:threads)thread.join();
        for(auto& failure:failures)if(failure)std::rethrow_exception(failure);
        require(rt.call("query",{db,s("SELECT count(*) AS total FROM t")},nullptr,1).list[0].dict.at("total").n==40,"lost writes");
        auto separate=rt.call("connect",{cfg()},nullptr,1);error([&]{rt.call("query",{separate,s("SELECT * FROM t")},nullptr,1);},"does not exist");
    });
    test("file persistence, same-file sessions, readonly and close rollback",[]{
        Folder folder;SqlRuntime rt;auto c=cfg();c.dict["database"]=s((folder.path/"data.duckdb").u8string());
        auto db=rt.call("connect",{c},nullptr,1);rt.call("script",{db,s("CREATE TABLE t(value INTEGER); INSERT INTO t VALUES(42);")},nullptr,1);
        auto session=rt.call("connect",{c},nullptr,2);require(rt.call("query",{session,s("SELECT value FROM t")},nullptr,2).list[0].dict.at("value").n==42,"same-file session");
        rt.call("close",{session},nullptr,2);rt.call("begin",{db},nullptr,1);rt.call("execute",{db,s("INSERT INTO t VALUES(7)")},nullptr,1);rt.call("close",{db},nullptr,1);
        c.dict["readonly"]=AxonValue::from(true);c.dict["create"]=AxonValue::from(false);auto ro=rt.call("connect",{c},nullptr,1);
        require(rt.call("query",{ro,s("SELECT count(*) AS total FROM t")},nullptr,1).list[0].dict.at("total").n==1,"close rollback/persistence");
        error([&]{rt.call("execute",{ro,s("INSERT INTO t VALUES(9)")},nullptr,1);});rt.call("close",{ro},nullptr,1);
    });
    test("local CSV and Parquet without downloading extensions",[]{
        Folder folder;SqlRuntime rt;auto db=rt.call("connect",{cfg()},nullptr,1);
        for(const auto& format:{std::string("CSV"),std::string("PARQUET")}) {
            auto path=(folder.path/("data."+format)).u8string();
            rt.call("execute",{db,s("COPY (SELECT 1 AS id, 'café' AS name UNION ALL SELECT 2,'Axon') TO "+literal(path)+" (FORMAT "+format+")")},nullptr,1);
            const auto reader=format=="CSV"?"read_csv":"read_parquet";
            auto rows=rt.call("query",{db,s(std::string("SELECT count(*) AS count,sum(id) AS total FROM ")+reader+"(?)"),list({s(path)})},nullptr,1);
            require(rows.list[0].dict.at("count").n==2&&rows.list[0].dict.at("total").n==3,"analytic file read");
        }
    });
    test("pure configuration validation and engine-specific rejection",[]{
        SqlRuntime rt;auto c=cfg();c.dict["database"]=s("missing-folder/never.duckdb");c.dict["name"]=s("deferred");require(rt.call("validate",{c},nullptr,1).b,"pure validation");
        error([&]{rt.call("connection",{s("deferred")},nullptr,1);},"unknown");
        c=cfg();c.dict["busy_timeout"]=n(1);error([&]{rt.call("validate",{c},nullptr,1);},"unknown connection option");
        c=cfg();c.dict["threads"]=n(1.5);error([&]{rt.call("validate",{c},nullptr,1);},"integer");
        c=cfg();c.dict["memory_limit"]=s("unlimited");error([&]{rt.call("validate",{c},nullptr,1);},"memory_limit");
    });
    std::cout<<passed<<" passed, "<<failed<<" failed\n";return failed?1:0;
}
