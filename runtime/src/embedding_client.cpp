#include "embedding_client.h"
#include "document_io.h"
#include "http_client.h"
#include "model_provider.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <set>
#include <thread>

namespace axon {
namespace {
using V = AxonValue;
[[noreturn]] void fail(const std::string &message) {
  throw std::runtime_error("EmbeddingError: " + message);
}
V object() {
  V out;
  out.kind = V::Kind::Dict;
  return out;
}
V list() {
  V out;
  out.kind = V::Kind::List;
  return out;
}
V str(const std::string &value) { return V::from(value); }
const V &field(const V &value, const std::string &key) {
  static const V missing;
  if (value.kind != V::Kind::Dict)
    return missing;
  const auto found = value.dict.find(key);
  return found == value.dict.end() ? missing : found->second;
}
struct Config {
  std::string model = "nomic-embed-text", base_url = "http://localhost:11434",
              base_url_env, api_key_env, ca_file, revision;
  size_t dimensions = 768, max_batch = 16, max_input = 262144,
         max_response = 8388608, max_in_flight = 2;
  double timeout = 30, connect_timeout = 5;
};
Config config(V &attrs) {
  if (attrs.kind != V::Kind::Dict)
    fail("profile attributes must be a configuration object");
  if (attrs.dict.count("endpoint")) {
    if (attrs.dict.count("base_url") || attrs.dict.count("base_url_env"))
      fail("conflicting endpoint/base_url attributes");
    attrs.dict["base_url"] = attrs.dict.at("endpoint");
    attrs.dict.erase("endpoint");
  }
  if (attrs.dict.count("dim")) {
    if (attrs.dict.count("dimensions"))
      fail("conflicting dim/dimensions attributes");
    attrs.dict["dimensions"] = attrs.dict.at("dim");
    attrs.dict.erase("dim");
  }
  const std::set<std::string> allowed = {
      "provider",           "model",           "base_url",
      "base_url_env",       "api_key_env",     "ca_file",
      "revision",           "dimensions",      "request_timeout",
      "connect_timeout",    "max_batch_items", "max_input_bytes",
      "max_response_bytes", "max_in_flight"};
  for (const auto &item : attrs.dict)
    if (!allowed.count(item.first))
      fail("unsupported profile attribute '" + item.first + "'");
  if (attrs.dict.count("base_url") && attrs.dict.count("base_url_env"))
    fail("choose base_url or base_url_env");
  auto text = [&](const std::string &key, const std::string &fallback) {
    auto it = attrs.dict.find(key);
    if (it == attrs.dict.end())
      return fallback;
    const auto &value = it->second;
    if (value.kind != V::Kind::String || value.s.empty() ||
        value.s.size() > 4096 || value.s.find('\0') != std::string::npos ||
        value.s.find_first_of("\r\n") != std::string::npos)
      fail("invalid text attribute '" + key + "'");
    return value.s;
  };
  auto number = [&](const std::string &key, double fallback, double minimum,
                    double maximum, bool integral) {
    auto it = attrs.dict.find(key);
    if (it == attrs.dict.end())
      return fallback;
    const auto &v = it->second;
    if (v.kind != V::Kind::Number || !std::isfinite(v.n) || v.n < minimum ||
        v.n > maximum || (integral && std::floor(v.n) != v.n))
      fail("invalid numeric attribute '" + key + "'");
    return v.n;
  };
  if (text("provider", "ollama") != "ollama")
    fail("embedding provider is not implemented; supported provider: ollama");
  Config out;
  out.model = text("model", out.model);
  if (out.model.size() > 512)
    fail("model name is too long");
  out.base_url_env = text("base_url_env", "");
  out.base_url = text("base_url", out.base_url_env.empty() ? out.base_url : "");
  out.api_key_env = text("api_key_env", "");
  out.ca_file = text("ca_file", "");
  out.revision = text("revision", "");
  for (const auto &reference : {out.base_url_env, out.api_key_env})
    if (!reference.empty() && !model_environment_name(reference))
      fail("invalid environment variable reference");
  if (!out.base_url.empty()) {
    try {
      validate_model_base_url(out.base_url, !out.api_key_env.empty());
    } catch (const std::exception &) {
      fail("invalid/insecure base_url (no userinfo, query or fragment)");
    }
  }
  out.dimensions =
      static_cast<size_t>(number("dimensions", 768, 1, 16384, true));
  out.max_batch =
      static_cast<size_t>(number("max_batch_items", 16, 1, 256, true));
  out.max_input =
      static_cast<size_t>(number("max_input_bytes", 262144, 1, 4194304, true));
  out.max_response = static_cast<size_t>(
      number("max_response_bytes", 8388608, 1, 67108864, true));
  out.max_in_flight =
      static_cast<size_t>(number("max_in_flight", 2, 1, 64, true));
  out.timeout = number("request_timeout", 30, .001, 3600, false);
  out.connect_timeout = number("connect_timeout", 5, .001, 3600, false);
  attrs.dict["provider"] = str("ollama");
  attrs.dict["model"] = str(out.model);
  attrs.dict["dimensions"] = V::from(static_cast<double>(out.dimensions));
  attrs.dict["request_timeout"] = V::from(out.timeout);
  attrs.dict["connect_timeout"] = V::from(out.connect_timeout);
  for (const auto &item : std::vector<std::pair<std::string, size_t>>{
           {"max_batch_items", out.max_batch},
           {"max_input_bytes", out.max_input},
           {"max_response_bytes", out.max_response},
           {"max_in_flight", out.max_in_flight}})
    attrs.dict[item.first] = V::from(static_cast<double>(item.second));
  if (!out.base_url.empty())
    attrs.dict["base_url"] = str(out.base_url);
  return out;
}
std::string environment(const std::string &name, bool secret = false) {
  const auto *raw = std::getenv(name.c_str());
  if (!raw || !*raw)
    fail("required environment variable is missing: " + name);
  std::string value(raw);
  if (value.size() > 16384 || value.find_first_of("\r\n") != std::string::npos)
    fail("invalid environment value");
  if (secret)
    for (unsigned char c : value)
      if (c <= 32 || c == 127)
        fail("invalid credential environment value");
  return value;
}
size_t escaped_bytes(const std::string &text) {
  size_t bytes = 2;
  for (unsigned char c : text)
    bytes += c == '"' || c == '\\' ? 2 : c < 32 ? 6 : 1;
  return bytes;
}
} // namespace
class EmbeddingClient {
public:
  const std::shared_ptr<const EmbeddingProfile> profile;
  const Config cfg;
  const std::weak_ptr<int> runtime;
  const uintptr_t owner;
  std::shared_ptr<std::atomic<bool>> closed =
      std::make_shared<std::atomic<bool>>(false);
  std::mutex mutex;
  size_t active = 0;
  EmbeddingClient(std::shared_ptr<const EmbeddingProfile> p,
                  const std::shared_ptr<int> &identity, uintptr_t creator)
      : profile(std::move(p)), cfg([&] {
          V attrs = object();
          attrs.dict = profile->attributes;
          return config(attrs);
        }()),
        runtime(identity), owner(creator) {}
  ~EmbeddingClient() { closed->store(true); }
  bool close() {
    std::lock_guard<std::mutex> lock(mutex);
    return !closed->exchange(true);
  }
};
bool EmbeddingRuntime::matches_profile(const V& client,const V& profile) const {
  return client.kind==V::Kind::EmbeddingClient && client.embedding_client && profile.kind==V::Kind::Embedding &&
         client.embedding_client->runtime.lock()==identity && !client.embedding_client->closed->load() &&
         client.embedding_client->profile==profile.embedding;
}
EmbeddingRuntime::EmbeddingRuntime() = default;
EmbeddingRuntime::~EmbeddingRuntime() {
  for (auto &weak : clients)
    if (auto client = weak.lock())
      client->close();
}
V EmbeddingRuntime::profile(const std::string &name, const V &attributes) {
  V attrs = attributes;
  config(attrs);
  auto profile = std::make_shared<EmbeddingProfile>();
  profile->name = name;
  profile->attributes = std::move(attrs.dict);
  V out;
  out.kind = V::Kind::Embedding;
  out.embedding = std::move(profile);
  return out;
}
void EmbeddingRuntime::release_owner(uintptr_t owner) noexcept {
  try {
    std::lock_guard<std::mutex> lock(mutex);
    for (auto &weak : clients)
      if (auto client = weak.lock())
        if (client->owner == owner)
          client->close();
  } catch (...) {
  }
}
V EmbeddingRuntime::call(const std::string &operation,
                         const std::vector<V> &args,
                         std::shared_ptr<const ExecutionControl> inherited,
                         uintptr_t owner) {
  const ExecutionControl parent = inherited ? *inherited : ExecutionControl();
  parent.check();
  if (operation == "validate" || operation == "open") {
    if (args.size() != 1 || args[0].kind != V::Kind::Embedding ||
        !args[0].embedding)
      fail(operation + " requires one named embedding profile");
    V attrs = object();
    attrs.dict = args[0].embedding->attributes;
    config(attrs);
    if (operation == "validate")
      return V::from(true);
    auto client =
        std::make_shared<EmbeddingClient>(args[0].embedding, identity, owner);
    std::lock_guard<std::mutex> lock(mutex);
    clients.erase(std::remove_if(clients.begin(), clients.end(),
                                 [](const auto &weak) {
                                   auto c = weak.lock();
                                   return !c || c->closed->load();
                                 }),
                  clients.end());
    if (clients.size() >= 1024)
      fail("open client limit exceeded");
    clients.push_back(client);
    V value;
    value.kind = V::Kind::EmbeddingClient;
    value.embedding_client = std::move(client);
    return value;
  }
  if (operation != "close" && operation != "is_open" && operation != "info" &&
      operation != "encode")
    fail("unknown embedding operation");
  if (args.size() != (operation == "encode" ? 2U : 1U) ||
      args[0].kind != V::Kind::EmbeddingClient || !args[0].embedding_client)
    fail("invalid arguments; expected an embedding client handle");
  auto client = args[0].embedding_client;
  if (client->runtime.lock() != identity)
    fail("client belongs to another runtime or its runtime has ended");
  if (operation == "close") {
    if (client->owner != owner)
      fail("only the creating owner may close this client");
    return V::from(client->close());
  }
  if (operation == "is_open")
    return V::from(!client->closed->load());
  if (operation == "info") {
    V out = object();
    out.dict["profile"] = str(client->profile->name);
    out.dict["provider"] = str("ollama");
    out.dict["model"] = str(client->cfg.model);
    out.dict["dimensions"] =
        V::from(static_cast<double>(client->cfg.dimensions));
    out.dict["is_open"] = V::from(!client->closed->load());
    out.dict["max_in_flight"] =
        V::from(static_cast<double>(client->cfg.max_in_flight));
    return out;
  }
  auto control = parent.child(client->cfg.timeout, "embedding request")
                     .linked_cancel(client->closed);
  try {
    const auto &texts = args[1];
    if (texts.kind != V::Kind::List || texts.list.empty() ||
        texts.list.size() > client->cfg.max_batch)
      fail("encode requires a non-empty bounded list of strings");
    if (texts.list.size() * client->cfg.dimensions > 262144)
      fail("batch vector value budget exceeded");
    size_t bytes = 0, request_bytes = 128 + escaped_bytes(client->cfg.model);
    for (const auto &item : texts.list) {
      if (item.kind != V::Kind::String || item.s.empty())
        fail("each embedding input must be a non-empty string");
      bytes += item.s.size();
      request_bytes += escaped_bytes(item.s) + 1;
      if (bytes > client->cfg.max_input)
        fail("input byte budget exceeded");
      if (request_bytes > 8U * 1024U * 1024U)
        fail("encoded request byte budget exceeded");
    }
    struct Slot {
      EmbeddingClient &client;
      bool acquired = false;
      Slot(EmbeddingClient &c, const ExecutionControl &budget) : client(c) {
        for (;;) {
          budget.check();
          std::unique_lock<std::mutex> lock(client.mutex);
          if (client.closed->load())
            fail("client is closed");
          if (client.active < client.cfg.max_in_flight) {
            ++client.active;
            acquired = true;
            break;
          }
          lock.unlock();
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
      }
      ~Slot() {
        if (acquired) {
          std::lock_guard<std::mutex> lock(client.mutex);
          --client.active;
        }
      }
    } slot(*client, control);
    std::string base = client->cfg.base_url;
    if (!client->cfg.base_url_env.empty())
      base = environment(client->cfg.base_url_env);
    try {
      validate_model_base_url(base, !client->cfg.api_key_env.empty());
    } catch (const std::exception &) {
      fail("resolved endpoint is invalid or insecure");
    }
    while (!base.empty() && base.back() == '/')
      base.pop_back();
    V payload = object();
    payload.dict["model"] = str(client->cfg.model);
    payload.dict["input"] = texts;
    payload.dict["truncate"] = V::from(false);
    V options = object(), headers = object();
    headers.dict["content-type"] = str("application/json");
    if (!client->cfg.api_key_env.empty())
      headers.dict["authorization"] =
          str("Bearer " + environment(client->cfg.api_key_env, true));
    options.dict["headers"] = headers;
    options.dict["follow_redirects"] = V::from(false);
    options.dict["timeout"] = V::from(client->cfg.timeout);
    options.dict["connect_timeout"] = V::from(client->cfg.connect_timeout);
    options.dict["max_body_bytes"] =
        V::from(static_cast<double>(client->cfg.max_response));
    if (!client->cfg.ca_file.empty())
      options.dict["ca_file"] = str(client->cfg.ca_file);
    V response;
    try {
      response =
          http_module_call("post", {str(base + "/api/embed"), payload, options},
                           std::make_shared<const ExecutionControl>(control));
    } catch (const ExecutionInterrupted &) {
      throw;
    } catch (const std::exception &) {
      fail("HTTP transport failed (TLS/network/framing/budget); no retry");
    }
    const auto &status = field(response, "status");
    if (status.kind != V::Kind::Number || status.n < 200 || status.n >= 300)
      fail("HTTP " +
           std::to_string(status.kind == V::Kind::Number
                              ? static_cast<int>(status.n)
                              : 0) +
           "; no retry");
    V body;
    try {
      body = http_parse_json_bounded(
          field(response, "body").s,
          texts.list.size() * client->cfg.dimensions + texts.list.size() + 64);
    } catch (const std::exception &) {
      fail("invalid JSON embedding response or decoded value budget exceeded");
    }
    if (body.kind != V::Kind::Dict || !field(body, "error").is_null())
      fail("provider error envelope");
    const auto &reported = field(body, "model");
    auto canonical = [](const std::string &model) {
      return model.find(':') == std::string::npos ? model + ":latest" : model;
    };
    if (reported.kind != V::Kind::String ||
        canonical(reported.s) != canonical(client->cfg.model))
      fail("returned model does not match the requested model");
    const auto &vectors = field(body, "embeddings");
    if (vectors.kind != V::Kind::List ||
        vectors.list.size() != texts.list.size())
      fail("embedding count mismatch");
    V converted = list();
    for (const auto &vector : vectors.list) {
      control.check();
      if (vector.kind != V::Kind::List ||
          vector.list.size() != client->cfg.dimensions)
        fail("embedding dimension mismatch");
      V out = list();
      out.list.reserve(vector.list.size());
      long double norm = 0;
      for (const auto &item : vector.list) {
        if (item.kind != V::Kind::Number || !std::isfinite(item.n) ||
            std::abs(item.n) > FLT_MAX)
          fail("invalid finite float32 vector value");
        const float f = static_cast<float>(item.n);
        if (!std::isfinite(f) || (item.n != 0 && f == 0))
          fail("vector float32 conversion overflow/underflow");
        norm += static_cast<long double>(f) * f;
        out.list.push_back(V::from(static_cast<double>(f)));
      }
      if (norm == 0)
        fail("zero-norm embedding is not usable for cosine retrieval");
      converted.list.push_back(std::move(out));
    }
    V usage = object();
    const auto &tokens = field(body, "prompt_eval_count");
    if (!tokens.is_null() &&
        (tokens.kind != V::Kind::Number || !std::isfinite(tokens.n) ||
         tokens.n < 0 || tokens.n > 9007199254740991.0 ||
         std::floor(tokens.n) != tokens.n))
      fail("invalid embedding usage count");
    usage.dict["input_tokens"] = tokens;
    V descriptor = object();
    descriptor.dict["provider"] = str("ollama");
    descriptor.dict["model"] = str(client->cfg.model);
    descriptor.dict["dimensions"] =
        V::from(static_cast<double>(client->cfg.dimensions));
    descriptor.dict["revision"] =
        client->cfg.revision.empty() ? V::null() : str(client->cfg.revision);
    descriptor.dict["revision_verified"] = V::from(false);
    descriptor.dict["normalization"] = str("none_applied");
    V result = object();
    result.dict["vectors"] = std::move(converted);
    result.dict["dimensions"] =
        V::from(static_cast<double>(client->cfg.dimensions));
    result.dict["count"] = V::from(static_cast<double>(texts.list.size()));
    result.dict["profile"] = str(client->profile->name);
    result.dict["identity"] = descriptor;
    result.dict["usage"] = usage;
    control.check();
    return result;
  } catch (const ExecutionInterrupted &) {
    parent.check();
    if (client->closed->load())
      fail("client was closed during encode");
    throw;
  }
}
} // namespace axon
