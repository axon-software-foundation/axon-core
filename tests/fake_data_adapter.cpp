// Protocol faults belong only in tests; this executable is never installed.
#include "data_wire.h"
#include "process_arguments.h"
#include <iostream>
#include <thread>
namespace fs=std::filesystem;
using namespace axon::data_wire;
int main(int argc,char** argv) {
    try {
        const auto args=axon::process_arguments(argc,argv);
        if(args.size()!=5)return 2;
        auto root=fs::u8path(args[2]);
        const auto mode=fs::u8path(args[0]).filename().u8string();
        if(mode.find("silent")!=std::string::npos)for(;;)std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if(mode.find("early")!=std::string::npos)return 3;
        auto ready=envelope();ready.dict["driver"]=str("duckdb");
        if(mode.find("legacy_mongo")!=std::string::npos)ready.dict["driver"]=str("mongodb");
        if(mode.find("features_ok")!=std::string::npos) {V features=list();features.list.push_back(str("mongodb.transactions.v1"));ready.dict["features"]=features;}
        if(mode.find("features_bad")!=std::string::npos)ready.dict["features"]=str("invalid");
        if(mode.find("wrong")!=std::string::npos)ready.dict["protocol"]=str("unknown/2");
        write(root/"ready.json",ready);
        for(;;) {
            for(const auto& file:fs::directory_iterator(root)) {
                const auto name=file.path().filename().string();
                if(name.rfind("request-",0)!=0||file.path().extension()!=".json")continue;
                auto request=read(file.path());axon::data_wire::remove(file.path());
                const auto request_id=text(request,"id"),method=text(request,"method");
                if(method=="exit")return 4;
                if(method=="noise") {std::cerr<<std::string(70000,'x')<<std::flush;for(;;)std::this_thread::sleep_for(std::chrono::milliseconds(10));}
                const auto cancel=root/("cancel-"+request_id);
                if(method=="ignore")for(;;)std::this_thread::sleep_for(std::chrono::milliseconds(10));
                if(method=="wait")while(!fs::exists(cancel))std::this_thread::sleep_for(std::chrono::milliseconds(2));
                auto response=envelope();response.dict["id"]=str(request_id);response.dict["ok"]=V::from(method!="error");
                if(method=="error"){response.dict["kind"]=str("sql");response.dict["error"]=str("SqlError: injected SQL failure");}
                else if(mode.find("legacy_mongo")!=std::string::npos && method=="connect")response.dict["value"]=encode(str("legacy"));
                else if(mode.find("legacy_mongo")!=std::string::npos && method=="find")response.dict["value"]=encode(list());
                else if(mode.find("legacy_mongo")!=std::string::npos && method=="close")response.dict["value"]=encode(V::from(true));
                else if(method=="directory")response.dict["value"]=encode(str(root.u8string()));
                else response.dict["value"]=field(request,"args");
                if(method=="malformed")response.dict["id"]=str("999999999");
                write(root/("response-"+request_id+".json"),response);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
