#include "data_wire.h"
#include "external_data_process.h"
#include "sql_client.h"
#include "process_arguments.h"
#include <iostream>
#include <functional>
#include <future>
#include <limits>
#include <cstdlib>
namespace fs=std::filesystem;
using namespace axon;
using namespace axon::data_wire;
static void require(bool ok,const std::string& message){if(!ok)throw std::runtime_error(message);}
static void error(const std::function<void()>& f,const std::string& expected){try{f();}catch(const std::exception& e){require(std::string(e.what()).find(expected)!=std::string::npos,e.what());return;}throw std::runtime_error("expected "+expected);}
struct Folder {
    fs::path path=fs::temp_directory_path()/fs::u8path("axon adapter spaces ñ "+std::to_string(ExecutionControl::Clock::now().time_since_epoch().count()));
    Folder(){require(fs::create_directory(path),"create test directory");}
    ~Folder(){std::error_code ec;fs::remove_all(path,ec);}
};
int main(int argc,char** argv) {
    const auto args=process_arguments(argc,argv);if(args.size()!=2)return 2;
    Folder folder;
    auto copy=[&](const std::string& name){auto to=folder.path/fs::u8path(name+fs::u8path(args[1]).extension().u8string());fs::copy_file(fs::u8path(args[1]),to);return to.u8string();};
    const auto executable=copy("normal");
    int passed=0,failed=0;
    auto test=[&](const char* name,const std::function<void()>& f){try{f();++passed;std::cout<<"PASS "<<name<<'\n';}catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<'\n';}};
    test("typed wire preserves nested values, binary, NUL and arbitrary keys",[]{
        V value=dict(),binary;binary.kind=V::Kind::Bytes;binary.bytes={0,255,42};
        value.dict["__type__"]=str("bytes");value.dict["binary"]=binary;value.dict["nul"]=str(std::string("a\0b",3));
        V values=list();values.list={V(),V::from(true),V::from(42.5),str("café"),str("9223372036854775807")};value.dict["items"]=values;
        auto result=decode(json_parse(json_stringify(encode(value),0)));
        require(result.dict.at("binary").bytes==binary.bytes&&result.dict.at("nul").s.size()==3,"binary/NUL lost");
        require(json_stringify(encode(result),0)==json_stringify(encode(value),0),"typed roundtrip changed values");
        error([]{encode(V::from(std::numeric_limits<double>::infinity()));},"non-finite");
        error([]{decode(str("not tagged"));},"wire value");
        V deep=V();for(int i=0;i<62;++i){V next=list();next.list.push_back(std::move(deep));deep=std::move(next);}
        error([&]{encode(deep);},"nesting");
    });
    test("immutable protocol files preserve large multiline SQL diagnostics",[&]{
        auto path=folder.path/"frame.json";
        V frame=envelope();
        frame.dict["error"]=str("SqlError: postgresql: connection failed\r\n"+std::string(20000,'x')+"\nFATAL: missing database\r\n");
        V binary;binary.kind=V::Kind::Bytes;binary.bytes={0,26,255,13,10};
        frame.dict["value"]=encode(binary);
        for(int i=0;i<40;++i) {
            frame.dict["sequence"]=V::from(static_cast<double>(i));
            write(path,frame);
            auto actual=read(path);
            require(actual.dict.at("error").s==frame.dict.at("error").s,"diagnostic frame was truncated or translated");
            require(decode(actual.dict.at("value")).bytes==binary.bytes,"binary frame changed");
            require(actual.dict.at("sequence").n==i,"stale frame");
        }
        {std::ofstream out(path,std::ios::binary|std::ios::trunc);out<<"{";}
        error([&]{read(path);},"JSON");
        error([&]{read(folder.path/"missing-frame.json");},"protocol frame");
    });
#ifdef _WIN32
    test("Windows frame reads tolerate temporary sharing locks",[&]{
        auto path=folder.path/"temporarily-locked-frame.json";
        V frame=envelope();frame.dict["error"]=str("SqlError: postgresql: expected rejection");write(path,frame);
        HANDLE exclusive=CreateFileW(path.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        require(exclusive!=INVALID_HANDLE_VALUE,"create exclusive fixture lock");
        auto unlock=std::async(std::launch::async,[exclusive]{std::this_thread::sleep_for(std::chrono::milliseconds(80));CloseHandle(exclusive);});
        auto actual=read(path);unlock.get();
        require(actual.dict.at("error").s==frame.dict.at("error").s,"locked error response was lost");
    });
    test("Windows frame lock retries respect the parent budget",[&]{
        auto path=folder.path/"deadline-locked-frame.json";write(path,envelope());
        HANDLE exclusive=CreateFileW(path.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        require(exclusive!=INVALID_HANDLE_VALUE,"create budget fixture lock");
        auto unlock=std::async(std::launch::async,[exclusive]{std::this_thread::sleep_for(std::chrono::milliseconds(100));CloseHandle(exclusive);});
        auto control=ExecutionControl().child(.02,"frame lock test");
        error([&]{read(path,&control);},"TimeoutError:");unlock.get();
        require(read(path).dict.at("protocol").s==protocol,"read did not recover after unlock");
    });
#endif
    test("missing adapter is explicit and leaves SQLite and name registry usable",[&]{
        SqlRuntime rt;V cfg=dict();cfg.dict["driver"]=str("duckdb");cfg.dict["executable"]=str((folder.path/"missing-adapter").u8string());cfg.dict["name"]=str("recover");
        require(rt.call("validate",{cfg},nullptr,1).b,"validation must not launch an executable");
        error([&]{rt.call("connect",{cfg},nullptr,1);},"install the external adapter separately");
        cfg.dict.erase("executable");cfg.dict["driver"]=str("sqlite");auto db=rt.call("connect",{cfg},nullptr,1);
        require(rt.call("query",{db,str("SELECT 42 AS value")},nullptr,1).list[0].dict.at("value").n==42,"SQLite changed");
    });
    test("explicit executable with spaces and Unicode, echo and resource cleanup",[&]{
        std::string directory;
        {ExternalDataProcess process(resolve_data_executable(executable),"duckdb",ExecutionControl());
         require(!process.supports("mongodb.transactions.v1"),"legacy handshake advertised a new feature");
         directory=process.call("directory",{},1,ExecutionControl().child(3,"test")).s;
         auto result=process.call("echo",{str("ñ"),V::from(7.0)},1,ExecutionControl().child(3,"test"));
         require(result.list.size()==2&&result.list[0].s=="ñ"&&fs::exists(fs::u8path(directory)),"response mismatch");}
        require(!fs::exists(fs::u8path(directory)),"private session directory leaked");
    });
    test("optional handshake features and malformed declaration rejection",[&]{
        ExternalDataProcess process(copy("features_ok"),"duckdb",ExecutionControl());
        require(process.supports("mongodb.transactions.v1"),"declared feature was lost");
        require(!process.supports("unknown"),"undeclared feature accepted");
        error([&]{ExternalDataProcess invalid(copy("features_bad"),"duckdb",ExecutionControl());},"invalid adapter feature declaration");
    });
    test("legacy MongoDB adapter rejects new transactions locally and preserves CRUD",[&]{
        SqlRuntime runtime;V cfg=dict();cfg.dict["driver"]=str("mongodb");cfg.dict["database"]=str("axon_test");
        cfg.dict["connection_string_env"]=str("AXON_LEGACY_TEST_URI");cfg.dict["executable"]=str(copy("legacy_mongo"));
        auto connection=runtime.call("connect",{cfg},nullptr,7);
        require(!runtime.call("capabilities",{connection},nullptr,7).dict.at("transactions").b,"legacy adapter advertised transactions");
        require(!runtime.call("capabilities",{connection},nullptr,7).dict.at("bulk_write").b,"legacy adapter advertised bulk writes");
        error([&]{runtime.call("bulk_write",{connection,str("records"),list()},nullptr,7);},"upgrade the external adapter");
        error([&]{runtime.call("begin",{connection},nullptr,7);},"upgrade the external adapter");
        require(runtime.call("find",{connection,str("records")},nullptr,7).list.empty(),"legacy CRUD was damaged");
        require(runtime.call("close",{connection},nullptr,7).b,"legacy close failed");
    });
    test("PATH discovery resolves a separately installed executable",[&]{
        const auto path=fs::u8path(executable);
#ifdef _WIN32
        DWORD count=GetEnvironmentVariableW(L"PATH",nullptr,0);std::vector<wchar_t> saved(count?count:1,L'\0');
        if(count)GetEnvironmentVariableW(L"PATH",saved.data(),count);
        SetEnvironmentVariableW(L"PATH",folder.path.c_str());
        try {require(fs::equivalent(fs::u8path(resolve_data_executable(path.filename().u8string())),path),"PATH resolution changed executable");}
        catch(...){SetEnvironmentVariableW(L"PATH",count?saved.data():nullptr);throw;}
        SetEnvironmentVariableW(L"PATH",count?saved.data():nullptr);
#else
        const char* old=std::getenv("PATH");const bool existed=old!=nullptr;const std::string saved=old?old:"";
        setenv("PATH",folder.path.c_str(),1);
        try {require(fs::equivalent(fs::u8path(resolve_data_executable(path.filename().u8string())),path),"PATH resolution changed executable");}
        catch(...){if(existed)setenv("PATH",saved.c_str(),1);else unsetenv("PATH");throw;}
        if(existed)setenv("PATH",saved.c_str(),1);else unsetenv("PATH");
#endif
    });
    test("failed startup and incompatible protocol",[&]{
        error([&]{ExternalDataProcess p(copy("early"),"duckdb",ExecutionControl().child(3,"startup"));},"before protocol handshake");
        error([&]{ExternalDataProcess p(copy("silent"),"duckdb",ExecutionControl().child(.05,"startup"));},"TimeoutError:");
        error([&]{ExternalDataProcess p(copy("wrong"),"duckdb",ExecutionControl().child(3,"startup"));},"unsupported database protocol");
    });
    test("SQL failures keep a healthy transport usable",[&]{
        ExternalDataProcess p(executable,"duckdb",ExecutionControl());error([&]{p.call("error",{},1,ExecutionControl().child(3,"test"));},"injected SQL failure");
        require(p.call("echo",{V::from(true)},1,ExecutionControl().child(3,"test")).list[0].b,"recovery failed");
    });
    test("concurrent requests correlate their responses",[&]{
        ExternalDataProcess p(executable,"duckdb",ExecutionControl());std::vector<std::future<double>> jobs;
        for(int i=0;i<12;++i)jobs.push_back(std::async(std::launch::async,[&,i]{return p.call("echo",{V::from(static_cast<double>(i))},static_cast<uintptr_t>(i),ExecutionControl().child(5,"test")).list[0].n;}));
        for(size_t i=0;i<jobs.size();++i)require(jobs[i].get()==static_cast<double>(i),"response crossed requests");
    });
    test("deadline cancellation is catchable and transport recovers",[&]{
        ExternalDataProcess p(executable,"duckdb",ExecutionControl());error([&]{p.call("wait",{},1,ExecutionControl().child(.05,"test"));},"TimeoutError:");
        require(p.alive()&&p.call("echo",{},1,ExecutionControl().child(3,"test")).list.empty(),"cancel recovery failed");
    });
    test("parent cancellation is propagated without poisoning a healthy worker",[&]{
        ExternalDataProcess p(executable,"duckdb",ExecutionControl());
        auto cancelled=std::make_shared<std::atomic<bool>>(false);
        auto pending=std::async(std::launch::async,[&]{error([&]{p.call("wait",{},1,ExecutionControl(cancelled));},"CancelledError:");});
        std::this_thread::sleep_for(std::chrono::milliseconds(50));cancelled->store(true);pending.get();
        require(p.alive()&&p.call("echo",{},1,ExecutionControl().child(3,"test")).list.empty(),"parent cancellation recovery failed");
    });
    test("unresponsive adapter is killed after bounded cancellation grace",[&]{
        ExternalDataProcess p(executable,"duckdb",ExecutionControl());auto start=ExecutionControl::Clock::now();
        error([&]{p.call("ignore",{},1,ExecutionControl().child(.05,"test"));},"TimeoutError:");
        require(!p.alive()&&std::chrono::duration<double>(ExecutionControl::Clock::now()-start).count()<5,"unbounded cancellation");
    });
    test("process death, malformed replies and excessive diagnostics invalidate transport",[&]{
        for(const auto& operation:{"exit","malformed","noise"}) {
            ExternalDataProcess p(executable,"duckdb",ExecutionControl());
            error([&]{p.call(operation,{},1,ExecutionControl().child(3,"test"));},operation==std::string("exit")?"exited":operation==std::string("noise")?"diagnostic output limit":"identifier mismatch");
            require(!p.alive(),"failed transport remained alive");
        }
    });
    std::cout<<passed<<" passed, "<<failed<<" failed\n";return failed?1:0;
}
