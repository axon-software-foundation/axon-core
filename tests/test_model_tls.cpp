#include "http_tls_fixture.h"
#include "../runtime/include/model_provider.h"
#include <csignal>
#include <iostream>
#include <cstdlib>

using namespace axon;
static void require(bool ok,const char* message) {if(!ok) throw std::runtime_error(message);}
int main() {
#ifndef _WIN32
    std::signal(SIGPIPE,SIG_IGN);
    setenv("AXON_MODEL_TLS_KEY","model-test-secret-canary",1);
    setenv("NO_PROXY","127.0.0.1,localhost",1);
#else
    _putenv_s("AXON_MODEL_TLS_KEY","model-test-secret-canary");
    _putenv_s("NO_PROXY","127.0.0.1,localhost");
#endif
    try {
        HttpTlsFixture pki;
        for(const std::string name:{"openai","anthropic","gemini"}) {
            const std::string reply=name=="openai"
                ? R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"secure"}]}],"usage":{"input_tokens":7,"output_tokens":3}})"
                : name=="anthropic"
                ? R"({"type":"message","role":"assistant","stop_reason":"end_turn","content":[{"type":"text","text":"secure"}],"usage":{"input_tokens":7,"output_tokens":3}})"
                : R"({"candidates":[{"finishReason":"STOP","content":{"role":"model","parts":[{"text":"secure"}]}}],"usageMetadata":{"promptTokenCount":7,"candidatesTokenCount":3}})";
            std::atomic<bool> header_ok{false};
            HttpFixture server([&](const std::string& request) {
                const auto first=request.find("\r\n"),header_end=request.find("\r\n\r\n");
                const auto secret=request.find("model-test-secret-canary");
                header_ok=secret>first && secret<header_end;
                return HttpFixture::response(reply);
            },pki.certificate_file,pki.key_file);
            LLMRequest req;req.provider=name;req.model="fixture";req.api_key_env="AXON_MODEL_TLS_KEY";
            req.base_url=server.url("/v1");req.ca_file=pki.ca_file;req.request_timeout=3;
            req.messages.push_back({"user","hello",0});
            auto response=make_remote_model_provider(name)->complete(req);
            require(response.content=="secure" && response.tokens_in==7 && response.tokens_out==3,"TLS response/usage decoding");
            require(header_ok.load(),"credential escaped its HTTP header");
            require(server.requests==1,"TLS call was replayed");
            req.ca_file.clear();bool rejected=false;
            try {complete_model_http(req);} catch(const std::exception& error) {
                const std::string message=error.what();rejected=message.find("HTTP transport failed")!=std::string::npos;
                require(message.find("model-test-secret-canary")==std::string::npos,"TLS error leaked credential");
            }
            require(rejected && server.requests==1,"untrusted CA accepted or request sent");
            req.ca_file=pki.ca_file;req.base_url="https://localhost:"+std::to_string(server.port)+"/v1";
            rejected=false;try {complete_model_http(req);} catch(const std::exception&) {rejected=true;}
            require(rejected && server.requests==1,"TLS hostname mismatch accepted");
            req.base_url=server.url("/v1");
            auto cancellation=std::make_shared<std::atomic<bool>>(true);
            req.control=std::make_shared<const ExecutionControl>(cancellation);
            rejected=false;try {complete_model_http(req);} catch(const ExecutionInterrupted&) {rejected=true;}
            require(rejected && server.requests==1,"cancelled model request sent");
            std::cout<<"PASS "<<name<<": trusted TLS, auth headers, usage, trust rejection, hostname and cancellation\n";
        }
        return 0;
    } catch(const std::exception& error) {std::cerr<<"FAIL model TLS: "<<error.what()<<'\n';return 1;}
}
