#include "model_provider.h"
#include "http_client.h"
#include "document_io.h"
#include <curl/curl.h>
#include <cmath>
#include <cctype>
#include <climits>
#include <cstdlib>

namespace axon {
namespace {
using V=AxonValue;
[[noreturn]] void fail(const std::string& message) {throw std::runtime_error("model transport: "+message);}
V object() {V v;v.kind=V::Kind::Dict;return v;}
V array() {V v;v.kind=V::Kind::List;return v;}
V text(const std::string& s) {return V::from(s);}
const V& field(const V& value,const std::string& key) {
    static const V absent;
    if(value.kind!=V::Kind::Dict) return absent;
    const auto found=value.dict.find(key);return found==value.dict.end()?absent:found->second;
}
std::string string(const V& value) {return value.kind==V::Kind::String?value.s:std::string();}
int count(const V& value) {
    if(value.is_null()) return 0;
    if(value.kind!=V::Kind::Number || !std::isfinite(value.n) || value.n<0 || value.n>INT_MAX || std::floor(value.n)!=value.n)
        fail("invalid provider token usage");
    return static_cast<int>(value.n);
}
V message(const std::string& role,const std::string& content) {
    V v=object();v.dict["role"]=text(role);v.dict["content"]=text(content);return v;
}
std::string environment(const std::string& name,bool secret=false) {
    if(!model_environment_name(name)) fail("invalid environment reference");
    const char* raw=std::getenv(name.c_str());
    if(!raw||!*raw) fail("required environment variable is missing: "+name);
    std::string result(raw);
    if(result.size()>16384 || result.find_first_of("\r\n")!=std::string::npos) fail("invalid environment value for "+name);
    if(secret) for(unsigned char c:result) if(c<=32 || c==127) fail("invalid credential environment value");
    return result;
}
std::string model_path(const std::string& model) {
    std::string out;const char* hex="0123456789ABCDEF";
    for(unsigned char c:model) {
        if(std::isalnum(c)||c=='-'||c=='_'||c=='.') out+=static_cast<char>(c);
        else {out+='%';out+=hex[c>>4];out+=hex[c&15];}
    }
    return out;
}
class Remote final:public IProviderAdapter {
    std::string name;
public:
    explicit Remote(std::string provider):name(std::move(provider)) {}
    std::string provider_name() const override {return name;}
    bool supports_concurrent_requests() const override {return true;}
    // Registration is not a live connectivity/credential probe.
    bool is_available() override {return true;}
    LLMResponse complete(const LLMRequest& req) override {
        if(req.provider!=name) fail("provider request/adapter mismatch");
        return complete_model_http(req);
    }
};
}
bool model_environment_name(const std::string& name) {
    if(name.empty() || !(std::isalpha(static_cast<unsigned char>(name[0]))||name[0]=='_')) return false;
    for(unsigned char c:name) if(!(std::isalnum(c)||c=='_')) return false;
    return true;
}
void validate_model_base_url(const std::string& url,bool credentials) {
    if(url.empty()||url.size()>4096||url.find_first_of("\r\n\t ?#@")!=std::string::npos||url.find('\0')!=std::string::npos)
        fail("invalid base URL");
    std::unique_ptr<CURLU,decltype(&curl_url_cleanup)> parsed(curl_url(),curl_url_cleanup);
    if(!parsed || curl_url_set(parsed.get(),CURLUPART_URL,url.c_str(),0)!=CURLUE_OK) fail("invalid base URL");
    auto part=[&](CURLUPart name) {
        char* raw=nullptr;std::string out;
        if(curl_url_get(parsed.get(),name,&raw,0)==CURLUE_OK) {out=raw;curl_free(raw);}return out;
    };
    auto scheme=part(CURLUPART_SCHEME),host=part(CURLUPART_HOST);
    for(char& c:host) c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool loopback=host=="localhost"||host=="127.0.0.1"||host=="[::1]";
    if((scheme!="https"&&scheme!="http") || host.empty() || !part(CURLUPART_USER).empty() ||
       !part(CURLUPART_PASSWORD).empty() || (credentials && scheme!="https"&&!loopback))
        fail("HTTPS required outside loopback; URL credentials are not supported");
}
std::shared_ptr<IProviderAdapter> make_remote_model_provider(const std::string& provider) {
    if(provider!="openai"&&provider!="anthropic"&&provider!="gemini") fail("unsupported remote provider");
    return std::make_shared<Remote>(provider);
}
LLMResponse complete_model_http(const LLMRequest& req) {
    const bool ollama=req.provider=="ollama",openai=req.provider=="openai",anthropic=req.provider=="anthropic",gemini=req.provider=="gemini";
    if(!ollama&&!openai&&!anthropic&&!gemini) fail("unsupported HTTP model protocol");
    if(req.model.empty()||req.model.size()>512||req.model.find('\0')!=std::string::npos||req.model.find_first_of("\r\n")!=std::string::npos)
        fail("invalid model name");
    ExecutionControl control=req.control?*req.control:ExecutionControl();
    control=control.child(req.request_timeout>0?req.request_timeout:30,"model request");control.check();
    std::string base=req.base_url;
    if(!req.base_url_env.empty()) base=environment(req.base_url_env);
    if(base.empty()) base=openai?"https://api.openai.com/v1":anthropic?"https://api.anthropic.com/v1":gemini?"https://generativelanguage.googleapis.com/v1beta":"http://localhost:11434";
    validate_model_base_url(base,!ollama||!req.api_key_env.empty());
    while(!base.empty()&&base.back()=='/') base.pop_back();
    std::string key;
    if(!ollama||!req.api_key_env.empty()) {
        key=environment(!req.api_key_env.empty()?req.api_key_env:openai?"OPENAI_API_KEY":anthropic?"ANTHROPIC_API_KEY":"GEMINI_API_KEY",true);
    }
    V payload=object(),headers=object(),options=object(),messages=array();
    options.dict["timeout"]=V::from(req.request_timeout>0?req.request_timeout:30);
    options.dict["connect_timeout"]=V::from(req.connect_timeout);
    options.dict["max_body_bytes"]=V::from(static_cast<double>(req.max_response_bytes));
    options.dict["follow_redirects"]=V::from(false);
    if(!req.ca_file.empty()) options.dict["ca_file"]=text(req.ca_file);
    headers.dict["content-type"]=text("application/json");
    if(!key.empty()) headers.dict[anthropic?"x-api-key":gemini?"x-goog-api-key":"authorization"]=text((anthropic||gemini)?key:"Bearer "+key);
    if(anthropic) headers.dict["anthropic-version"]=text(req.api_version.empty()?"2026-10-21":req.api_version);
    options.dict["headers"]=std::move(headers);
    std::string system;
    for(const auto& turn:req.messages) {
        if(turn.role=="system") {if(!system.empty()) system+='\n';system+=turn.content;}
        else if(turn.role=="user"||turn.role=="assistant") {
            if(gemini) {
                V value=object(),part=object(),parts=array();part.dict["text"]=text(turn.content);parts.list.push_back(part);
                value.dict["role"]=text(turn.role=="assistant"?"model":"user");value.dict["parts"]=parts;messages.list.push_back(value);
            } else messages.list.push_back(message(turn.role,turn.content));
        } else fail("unsupported message role");
    }
    if(messages.list.empty()) {
        if(gemini) {V value=object(),part=object(),parts=array();part.dict["text"]=text("Respond.");parts.list.push_back(part);value.dict["role"]=text("user");value.dict["parts"]=parts;messages.list.push_back(value);}
        else messages.list.push_back(message("user","Respond."));
    }
    std::string route;
    if(ollama) {
        // Preserve the original ordered system prompts and all existing compute options.
        messages.list.clear();for(const auto& turn:req.messages) messages.list.push_back(message(turn.role,turn.content));
        V opts=object();opts.dict["temperature"]=V::from(req.temperature);opts.dict["num_predict"]=V::from(static_cast<double>(req.max_tokens));
        opts.dict["num_gpu"]=V::from(static_cast<double>(req.num_gpu));
        if(req.num_ctx>0) opts.dict["num_ctx"]=V::from(static_cast<double>(req.num_ctx));
        if(req.num_thread>0) opts.dict["num_thread"]=V::from(static_cast<double>(req.num_thread));
        if(req.main_gpu>0) opts.dict["main_gpu"]=V::from(static_cast<double>(req.main_gpu));
        if(req.num_batch>0) opts.dict["num_batch"]=V::from(static_cast<double>(req.num_batch));
        opts.dict["f16_kv"]=V::from(req.f16_kv);if(req.low_vram) opts.dict["low_vram"]=V::from(true);
        payload.dict["options"]=opts;payload.dict["messages"]=messages;payload.dict["stream"]=V::from(false);route="/api/chat";
    } else if(openai) {
        payload.dict["input"]=messages;if(!system.empty()) payload.dict["instructions"]=text(system);
        payload.dict["max_output_tokens"]=V::from(static_cast<double>(req.max_tokens));
        payload.dict["store"]=V::from(false);payload.dict["stream"]=V::from(false);
        if(req.temperature_explicit) payload.dict["temperature"]=V::from(req.temperature);
        route="/responses";
    } else if(anthropic) {
        if(req.temperature_explicit) fail("Anthropic API 2026-10-21 does not support temperature");
        payload.dict["messages"]=messages;if(!system.empty()) payload.dict["system"]=text(system);
        payload.dict["max_tokens"]=V::from(static_cast<double>(req.max_tokens));payload.dict["stream"]=V::from(false);route="/messages";
    } else {
        payload.dict["contents"]=messages;
        if(!system.empty()) {V instruction=object(),part=object(),parts=array();part.dict["text"]=text(system);parts.list.push_back(part);instruction.dict["parts"]=parts;payload.dict["systemInstruction"]=instruction;}
        V generation=object();generation.dict["maxOutputTokens"]=V::from(static_cast<double>(req.max_tokens));
        if(req.temperature_explicit) generation.dict["temperature"]=V::from(req.temperature);
        payload.dict["generationConfig"]=generation;route="/models/"+model_path(req.model)+":generateContent";
    }
    if(!gemini) payload.dict["model"]=text(req.model);
    const auto start=ExecutionControl::Clock::now();V response;
    try {response=http_module_call("post",{text(base+route),payload,options},std::make_shared<const ExecutionControl>(control));}
    catch(const ExecutionInterrupted&) {throw;}
    catch(const std::exception&) {fail("HTTP transport failed (TLS, network, framing or response budget); request was not retried");}
    const auto status=field(response,"status");
    if(status.kind!=V::Kind::Number || status.n<200 || status.n>=300) {
        fail("HTTP "+std::to_string(status.kind==V::Kind::Number?static_cast<int>(status.n):0)+"; request was not retried");
    }
    V body;
    try {body=http_module_call("json",{response},nullptr);}
    catch(const std::exception&) {fail("malformed JSON model response");}
    if(body.kind!=V::Kind::Dict || !field(body,"error").is_null()) fail("provider returned an error envelope");
    LLMResponse result{"",0,0,0,""};bool seen=false;
    if(ollama) {
        const auto& content=field(field(body,"message"),"content");
        if(content.kind!=V::Kind::String) fail("Ollama response is missing message.content");
        result.content=content.s;seen=true;result.tokens_in=count(field(body,"prompt_eval_count"));result.tokens_out=count(field(body,"eval_count"));result.finish_reason=string(field(body,"done_reason"));
    } else {
        V parts;const V* usage=&field(body,"usage");
        if(openai) {
            if(string(field(body,"status"))!="completed" || field(body,"output").kind!=V::Kind::List) fail("incomplete OpenAI response");
            parts=array();
            for(const auto& item:field(body,"output").list) {
                if(string(field(item,"type"))=="reasoning") continue;
                if(string(field(item,"type"))!="message" || string(field(item,"role"))!="assistant" || field(item,"content").kind!=V::Kind::List) fail("unsupported OpenAI response item");
                for(const auto& part:field(item,"content").list) parts.list.push_back(part);
            }
            result.finish_reason="completed";
        } else if(anthropic) {
            const auto reason=string(field(body,"stop_reason"));
            if(string(field(body,"type"))!="message" || string(field(body,"role"))!="assistant" || (reason!="end_turn"&&reason!="stop_sequence")) fail("incomplete or unsupported Anthropic response");
            parts=field(body,"content");result.finish_reason=reason;
        } else {
            const auto& candidates=field(body,"candidates");
            if(candidates.kind!=V::Kind::List || candidates.list.size()!=1 || string(field(candidates.list[0],"finishReason"))!="STOP") fail("blocked, incomplete or ambiguous Gemini response");
            parts=field(field(candidates.list[0],"content"),"parts");usage=&field(body,"usageMetadata");result.finish_reason="STOP";
        }
        if(parts.kind!=V::Kind::List) fail("missing text content");
        for(const auto& part:parts.list) {
            if(gemini && field(part,"thought").kind==V::Kind::Bool && field(part,"thought").b) continue;
            const auto& content=field(part,"text");
            if(content.kind!=V::Kind::String || (!gemini && string(field(part,"type"))!=(openai?"output_text":"text")) || !field(part,"functionCall").is_null()) fail("unsupported non-text model response");
            result.content+=content.s;seen=true;
        }
        result.tokens_in=count(field(*usage,gemini?"promptTokenCount":"input_tokens"));
        result.tokens_out=count(field(*usage,gemini?"candidatesTokenCount":"output_tokens"));
    }
    if(!seen) fail("model did not return user-visible text");
    if(!key.empty() && result.content.find(key)!=std::string::npos) fail("credential echoed in model response");
    control.check();result.latency_ms=std::chrono::duration<double,std::milli>(ExecutionControl::Clock::now()-start).count();return result;
}
}
