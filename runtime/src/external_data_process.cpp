#include "external_data_process.h"
#include "data_wire.h"
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <cerrno>
#include <exception>
#include <set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <spawn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <sys/stat.h>
extern char** environ;
#endif
namespace axon {
namespace {
using namespace data_wire;
namespace fs=std::filesystem;
#ifdef _WIN32
std::wstring wide(const std::string& s) {
    if(s.empty())return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0);
    if(!n)fail("invalid UTF-8 executable argument");
    std::wstring out(static_cast<size_t>(n),L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),out.data(),n);return out;
}
std::wstring quote(const std::string& raw) {
    auto s=wide(raw);std::wstring out=L"\"";size_t slashes=0;
    for(wchar_t c:s){if(c==L'\\'){++slashes;continue;}out.append(c==L'"'?slashes*2+1:slashes,L'\\');slashes=0;out+=c;}
    out.append(slashes*2,L'\\');return out+L'"';
}
#endif
struct Directory {
    fs::path path;
    Directory() {
        static std::atomic<uint64_t> sequence{0};
        for(int i=0;i<64;++i) {
            path=fs::temp_directory_path()/("axon-db-"+std::to_string(ExecutionControl::Clock::now().time_since_epoch().count())+"-"+std::to_string(sequence.fetch_add(1)));
#ifdef _WIN32
            std::error_code error;
            if(fs::create_directory(path,error))return;
#else
            // Set owner-only permissions at creation, not after an exposed interval.
            if(::mkdir(path.c_str(),0700)==0)return;
#endif
        }
        fail("cannot create private database session directory");
    }
    ~Directory(){std::error_code error;fs::remove_all(path,error);}
};
}
std::string resolve_data_executable(const std::string& executable) {
    using namespace data_wire;
    if(executable.empty()||executable.find('\0')!=std::string::npos)fail("adapter executable must be a non-empty path or command");
#ifdef _WIN32
    auto raw=wide(executable);
    if(executable.find_first_of("/\\:")!=std::string::npos) {
        std::error_code error;auto full=fs::canonical(fs::path(raw),error);
        if(!error&&fs::is_regular_file(full,error))return full.u8string();
    }else {
        // Search the configured PATH, not implicit system/current-directory fallbacks.
        DWORD n=GetEnvironmentVariableW(L"PATH",nullptr,0);
        std::vector<wchar_t> search(n?n:1,L'\0');
        if(n)GetEnvironmentVariableW(L"PATH",search.data(),n);
        if(n) {
            DWORD size=SearchPathW(search.data(),raw.c_str(),L".exe",0,nullptr,nullptr);
            if(size){std::vector<wchar_t> path(static_cast<size_t>(size)+1);if(SearchPathW(search.data(),raw.c_str(),L".exe",static_cast<DWORD>(path.size()),path.data(),nullptr)){
                std::error_code error;auto full=fs::canonical(fs::path(path.data()),error);
                if(!error&&fs::is_regular_file(full,error))return full.u8string();
            }}
        }
    }
#else
    std::vector<std::filesystem::path> candidates;
    if(executable.find('/')!=std::string::npos)candidates.emplace_back(executable);
    else {
        const char* value=std::getenv("PATH");std::string paths=value?value:"";size_t start=0;
        for(;;){auto end=paths.find(':',start);candidates.push_back(std::filesystem::path(paths.substr(start,end-start))/executable);if(end==std::string::npos)break;start=end+1;}
    }
    for(const auto& path:candidates){std::error_code error;if(std::filesystem::is_regular_file(path,error)&&access(path.c_str(),X_OK)==0){auto full=std::filesystem::canonical(path,error);if(!error)return full.u8string();}}
#endif
    fail("adapter executable not found: "+executable+"; install the external adapter separately, add it to PATH, or configure executable");
}
struct ExternalDataProcess::Impl {
    std::set<std::string> features;
    Directory directory;
    mutable std::mutex lifecycle;
    std::atomic<bool> stopped{false};
    std::atomic<uint64_t> next{1};
#ifdef _WIN32
    HANDLE process=nullptr,job=nullptr;
#else
    pid_t pid=0;bool reaped=false;
#endif
    bool running() {
        std::lock_guard<std::mutex> lock(lifecycle);
        if(stopped.load())return false;
#ifdef _WIN32
        return process&&WaitForSingleObject(process,0)==WAIT_TIMEOUT;
#else
        if(reaped||!pid)return false;
        int status=0;const auto result=waitpid(pid,&status,WNOHANG);
        if(result==pid){reaped=true;return false;}
        return result==0||(result<0&&errno==EINTR);
#endif
    }
    void stop() noexcept {
        std::lock_guard<std::mutex> lock(lifecycle);stopped.store(true);
#ifdef _WIN32
        if(job){TerminateJobObject(job,1);if(process)WaitForSingleObject(process,2000);CloseHandle(job);job=nullptr;}
        if(process){CloseHandle(process);process=nullptr;}
#else
        if(pid&&!reaped){kill(-pid,SIGKILL);while(waitpid(pid,nullptr,0)<0&&errno==EINTR){}reaped=true;}
#endif
    }
    void check_streams() {
        for(const auto* file:{"stdout","stderr"}) {
            std::error_code error;auto n=fs::file_size(directory.path/file,error);
            if(!error&&n>65536){stop();fail("adapter diagnostic output limit exceeded");}
        }
    }
    void launch(const std::string& executable) {
        if(executable.empty()||executable.find('\0')!=std::string::npos)fail("invalid adapter executable");
#ifdef _WIN32
        const auto parent=std::to_string(GetCurrentProcessId());
#else
        const auto parent=std::to_string(getpid());
#endif
        const std::vector<std::string> args={executable,"--session-dir",directory.path.u8string(),"--parent-pid",parent};
#ifdef _WIN32
        SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
        HANDLE in=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        auto output=[&](const char* name){return CreateFileW((directory.path/name).c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);};
        HANDLE out=output("stdout"),err=output("stderr");
        auto close=[&]{for(auto h:{in,out,err})if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);};
        if(in==INVALID_HANDLE_VALUE||out==INVALID_HANDLE_VALUE||err==INVALID_HANDLE_VALUE){close();fail("cannot create adapter streams");}
        STARTUPINFOEXW startup{};startup.StartupInfo.cb=sizeof(startup);startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput=in;startup.StartupInfo.hStdOutput=out;startup.StartupInfo.hStdError=err;
        SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,1,0,&bytes);std::vector<unsigned char> attributes(bytes);
        startup.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if(!InitializeProcThreadAttributeList(startup.lpAttributeList,1,0,&bytes)){close();fail("cannot initialize adapter handles");}
        HANDLE handles[]={in,out,err};
        if(!UpdateProcThreadAttribute(startup.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,sizeof(handles),nullptr,nullptr)){DeleteProcThreadAttributeList(startup.lpAttributeList);close();fail("cannot restrict adapter handles");}
        std::wstring cmd;for(const auto& arg:args){if(!cmd.empty())cmd+=L' ';cmd+=quote(arg);}
        PROCESS_INFORMATION child{};BOOL ok=CreateProcessW(nullptr,cmd.data(),nullptr,nullptr,TRUE,EXTENDED_STARTUPINFO_PRESENT|CREATE_NO_WINDOW|CREATE_SUSPENDED,nullptr,nullptr,&startup.StartupInfo,&child);
        auto code=GetLastError();DeleteProcThreadAttributeList(startup.lpAttributeList);close();
        if(!ok)fail("cannot start adapter '"+executable+"' (Windows error "+std::to_string(code)+"); install the external adapter separately or configure executable");
        process=child.hProcess;job=CreateJobObjectW(nullptr,nullptr);JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};info.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if(!job||!SetInformationJobObject(job,JobObjectExtendedLimitInformation,&info,sizeof(info))||!AssignProcessToJobObject(job,process)||ResumeThread(child.hThread)==static_cast<DWORD>(-1)) {
            TerminateProcess(process,1);WaitForSingleObject(process,2000);CloseHandle(child.hThread);stop();fail("cannot supervise adapter process");
        }
        CloseHandle(child.hThread);
#else
        posix_spawn_file_actions_t actions;
        int code=posix_spawn_file_actions_init(&actions);
        if(code)fail("cannot initialize adapter file actions");
        posix_spawnattr_t attr;
        code=posix_spawnattr_init(&attr);
        if(code){posix_spawn_file_actions_destroy(&actions);fail("cannot initialize adapter process attributes");}
        auto check=[&](int result){if(!code)code=result;};
        check(posix_spawn_file_actions_addopen(&actions,STDIN_FILENO,"/dev/null",O_RDONLY,0));
        check(posix_spawn_file_actions_addopen(&actions,STDOUT_FILENO,(directory.path/"stdout").c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600));
        check(posix_spawn_file_actions_addopen(&actions,STDERR_FILENO,(directory.path/"stderr").c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600));
        check(posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETPGROUP));
        check(posix_spawnattr_setpgroup(&attr,0));
        std::vector<char*> argv;for(const auto& arg:args)argv.push_back(const_cast<char*>(arg.c_str()));argv.push_back(nullptr);
        if(!code)code=posix_spawnp(&pid,executable.c_str(),&actions,&attr,argv.data(),environ);
        posix_spawn_file_actions_destroy(&actions);posix_spawnattr_destroy(&attr);
        if(code){pid=0;fail("cannot start adapter '"+executable+"' (OS error "+std::to_string(code)+"); install the external adapter separately or configure executable");}
#endif
    }
    ~Impl(){stop();}
};
ExternalDataProcess::ExternalDataProcess(const std::string& executable,const std::string& driver,const ExecutionControl& inherited):impl(std::make_unique<Impl>()) {
    auto control=inherited.child(30,"database adapter startup");impl->launch(executable);
    try {
        auto path=impl->directory.path/"ready.json";
        while(!std::filesystem::exists(path)){control.check();impl->check_streams();if(!impl->running())data_wire::fail("adapter exited before protocol handshake; install the matching external database adapter");std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        auto ready=data_wire::read(path,&control);data_wire::check_protocol(ready);
        if(data_wire::text(ready,"driver")!=driver)data_wire::fail("adapter does not provide the requested driver");
        auto features=ready.dict.find("features");
        if(features!=ready.dict.end()) {
            if(features->second.kind!=AxonValue::Kind::List || features->second.list.size()>64)
                data_wire::fail("invalid adapter feature declaration");
            for(const auto& feature:features->second.list) {
                if(feature.kind!=AxonValue::Kind::String || feature.s.size()>128)
                    data_wire::fail("invalid adapter feature name");
                impl->features.insert(feature.s);
            }
        }
    }catch(...){impl->stop();throw;}
}
ExternalDataProcess::~ExternalDataProcess()=default;
bool ExternalDataProcess::alive() const{return impl->running();}
bool ExternalDataProcess::supports(const std::string& feature) const{return impl->features.count(feature)!=0;}
AxonValue ExternalDataProcess::call(const std::string& method,const std::vector<AxonValue>& args,uintptr_t owner,const ExecutionControl& control) {
    using namespace data_wire;
    control.check();if(!impl->running())fail("adapter process is closed; reconnect explicitly");
    const auto id_string=std::to_string(impl->next.fetch_add(1));
    const auto root=impl->directory.path;
    const auto request_path=root/("request-"+id_string+".json"),response_path=root/("response-"+id_string+".json"),cancel_path=root/("cancel-"+id_string);
    V request=envelope(),data=list();data.list=args;
    request.dict["id"]=str(id_string);request.dict["method"]=str(method);request.dict["owner"]=str(std::to_string(owner));request.dict["args"]=encode(data);
    write(request_path,request);
    std::exception_ptr interruption;auto grace=ExecutionControl::Clock::time_point::max();
    try {
        while(!std::filesystem::exists(response_path)) {
            if(!interruption)try{control.check();}catch(...){interruption=std::current_exception();V marker=envelope();write(cancel_path,marker);grace=ExecutionControl::Clock::now()+std::chrono::seconds(2);}
            impl->check_streams();
            if(!impl->running())fail("adapter exited during request; connection is closed");
            if(ExecutionControl::Clock::now()>=grace){impl->stop();std::rethrow_exception(interruption);}
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        V result;bool success=false;std::string message,kind;
        try {
            V response=read(response_path,&control);check_protocol(response);
            if(text(response,"id")!=id_string)fail("response identifier mismatch");
            const auto& ok=field(response,"ok");if(ok.kind!=V::Kind::Bool)fail("invalid response status");
            success=ok.b;
            if(success)result=decode(field(response,"value"));
            else {message=text(response,"error");kind=text(response,"kind");if(kind!="sql"&&kind!="data"&&kind!="interrupted")fail("invalid response error kind");}
        }catch(...){impl->stop();throw;}
        data_wire::remove(response_path);data_wire::remove(cancel_path);
        if(interruption)std::rethrow_exception(interruption);
        control.check();
        if(!success){if(kind=="interrupted")throw ExecutionInterrupted(message);throw std::runtime_error(message);}
        return result;
    }catch(...){
        data_wire::remove(response_path);data_wire::remove(cancel_path);data_wire::remove(request_path);
        auto temporary=response_path;temporary+=".tmp";data_wire::remove(temporary);
        temporary=request_path;temporary+=".tmp";data_wire::remove(temporary);
        throw;
    }

}
} // namespace axon
