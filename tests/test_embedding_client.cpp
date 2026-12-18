#include "../runtime/include/data_wire.h"
#include "../runtime/include/embedding_client.h"
#include "http_tls_fixture.h"
#include <csignal>
#include <cstdlib>
#include <iostream>

using namespace axon;
using V = AxonValue;
static void require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
static V texts() {
  V v;
  v.kind = V::Kind::List;
  v.list = {V::from(std::string("hello"))};
  return v;
}
static V profile(const std::string &base, const std::string &ca = "",
                 double timeout = 3) {
  V attrs;
  attrs.kind = V::Kind::Dict;
  attrs.dict["base_url"] = V::from(base);
  attrs.dict["model"] = V::from(std::string("fixture"));
  attrs.dict["api_key_env"] = V::from(std::string("AXON_EMBED_TLS_KEY"));
  attrs.dict["dimensions"] = V::from(2.0);
  attrs.dict["request_timeout"] = V::from(timeout);
  attrs.dict["max_in_flight"] = V::from(1.0);
  if (!ca.empty())
    attrs.dict["ca_file"] = V::from(ca);
  return EmbeddingRuntime::profile("Test", attrs);
}
template <class F>
static void rejects(F action, const std::string &prefix = "EmbeddingError:") {
  bool failed = false;
  try {
    action();
  } catch (const std::exception &e) {
    failed = std::string(e.what()).find(prefix) == 0;
    require(std::string(e.what()).find("embedding-secret-canary") ==
                std::string::npos,
            "credential leaked");
  }
  require(failed, "expected typed rejection");
}
int main() {
#ifndef _WIN32
  std::signal(SIGPIPE, SIG_IGN);
  setenv("AXON_EMBED_TLS_KEY", "embedding-secret-canary", 1);
  setenv("NO_PROXY", "127.0.0.1,localhost", 1);
#else
  _putenv_s("AXON_EMBED_TLS_KEY", "embedding-secret-canary");
  _putenv_s("NO_PROXY", "127.0.0.1,localhost");
#endif
  try {
    const std::string reply =
        R"({"model":"fixture","embeddings":[[1,2]],"prompt_eval_count":3})";
    HttpTlsFixture pki;
    std::atomic<bool> header_ok{false};
    HttpFixture server(
        [&](const std::string &request) {
          header_ok = request.find("embedding-secret-canary") <
                      request.find("\r\n\r\n");
          return HttpFixture::response(reply);
        },
        pki.certificate_file, pki.key_file);
    EmbeddingRuntime runtime, foreign;
    auto call = [&](const std::string &op, const std::vector<V> &args,
                    uintptr_t owner = 1) {
      return runtime.call(op, args, {}, owner);
    };
    auto client = call("open", {profile(server.url("/test"), pki.ca_file)});
    require(server.requests == 0, "open performed I/O");
    auto out = call("encode", {client, texts()});
    require(out.dict.at("vectors").list[0].list[1].n == 2 && header_ok,
            "verified TLS vector/auth");
    require(server.requests == 1, "unexpected retry");
    auto untrusted = call("open", {profile(server.url("/test"))});
    rejects([&] { call("encode", {untrusted, texts()}); });
    auto mismatch = call(
        "open", {profile("https://localhost:" + std::to_string(server.port),
                         pki.ca_file)});
    rejects([&] { call("encode", {mismatch, texts()}); });
    require(server.requests == 1, "untrusted TLS sent a request");
    rejects([&] { foreign.call("info", {client}, {}, 1); });
    rejects([&] { call("close", {client}, 2); });
    auto cancelled = std::make_shared<std::atomic<bool>>(true);
    rejects(
        [&] {
          runtime.call("encode", {client, texts()},
                       std::make_shared<ExecutionControl>(cancelled), 1);
        },
        "CancelledError:");
    require(server.requests == 1, "cancelled call sent a request");
    auto child = call("open", {profile(server.url(), pki.ca_file)}, 2);
    runtime.release_owner(2);
    require(!call("is_open", {child}).b && call("is_open", {client}).b,
            "owner cleanup isolation");
    for (const auto &value : {profile(server.url()), client}) {
      rejects([&] { data_wire::encode(value); }, "SqlError:");
    }
    std::cout << "PASS embedding TLS, auth, trust/hostname, runtime identity "
                 "and owner lifecycle\n";

    std::atomic<bool> entered{false}, finished{false};
    HttpFixture slow([&](const std::string &) {
      entered = true;
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
      return HttpFixture::response(reply);
    });
    auto active = call("open", {profile(slow.url())});
    std::exception_ptr failure;
    std::thread running([&] {
      try {
        runtime.call("encode", {active, texts()}, {}, 2);
      } catch (...) {
        failure = std::current_exception();
      }
      finished = true;
    });
    const auto end = ExecutionControl::Clock::now() + std::chrono::seconds(3);
    while (!entered && !finished && ExecutionControl::Clock::now() < end)
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    const bool did_enter = entered.load();
    // The queued request's parent deadline includes admission waiting.
    bool queued_timeout = false;
    if (did_enter) {
      try {
        runtime.call("encode", {active, texts()},
                     std::make_shared<ExecutionControl>(
                         ExecutionControl().child(.03, "queue")),
                     2);
      } catch (const ExecutionInterrupted &) {
        queued_timeout = true;
      }
    }
    call("close", {active});
    running.join();
    require(did_enter && queued_timeout && slow.requests == 1,
            "queue timeout sent additional traffic");
    require(failure != nullptr,
            "closing client failed to cancel in-flight request");
    try {
      std::rethrow_exception(failure);
    } catch (const std::exception &e) {
      require(std::string(e.what()).find("EmbeddingError:") == 0,
              "close cancellation must be a client error");
    }
    std::cout << "PASS embedding admission deadline and close cancellation "
                 "without replay\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL embedding: " << error.what() << '\n';
    return 1;
  }
}
