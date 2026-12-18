#include "rag_runtime.h"
#include "document_io.h"
#include "http_client.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sqlite3.h>
#include <thread>

namespace axon {
std::string modules_sha256(const std::string &);
namespace {
using V = AxonValue;
using K = V::Kind;
namespace fs = std::filesystem;
[[noreturn]] void fail(const std::string &s) {
  throw std::runtime_error("RagError: " + s);
}
V dict() {
  V v;
  v.kind = K::Dict;
  return v;
}
V list() {
  V v;
  v.kind = K::List;
  return v;
}
V str(const std::string &s) { return V::from(s); }
V num(size_t n) { return V::from(static_cast<double>(n)); }
const V &get(const V &v, const std::string &key) {
  static const V missing;
  if (v.kind != K::Dict)
    return missing;
  auto it = v.dict.find(key);
  return it == v.dict.end() ? missing : it->second;
}
std::string text(const V &v, const std::string &label, size_t max,
                 bool empty = false) {
  if (v.kind != K::String || v.s.size() > max || (!empty && v.s.empty()) ||
      v.s.find('\0') != std::string::npos)
    fail("invalid " + label);
  return v.s;
}
void utf8(const std::string &s) {
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i++];
    if (c < 128) {
      if (c == 0)
        fail("NUL is not document text");
      continue;
    }
    unsigned cp = 0, n = 0, min = 0;
    if (c >= 0xc2 && c <= 0xdf) {
      cp = c & 31;
      n = 1;
      min = 128;
    } else if (c >= 0xe0 && c <= 0xef) {
      cp = c & 15;
      n = 2;
      min = 2048;
    } else if (c >= 0xf0 && c <= 0xf4) {
      cp = c & 7;
      n = 3;
      min = 65536;
    } else
      fail("invalid UTF-8 text");
    if (i + n > s.size())
      fail("truncated UTF-8 text");
    while (n--) {
      unsigned char d = s[i++];
      if ((d & 0xc0) != 0x80)
        fail("invalid UTF-8 continuation");
      cp = (cp << 6) | (d & 63);
    }
    if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
      fail("invalid UTF-8 scalar");
  }
}
std::string label(const V &v, const std::string &name, size_t max) {
  auto s = text(v, name, max);
  utf8(s);
  if (s.find_first_of("\r\n") != std::string::npos)
    fail("multiline " + name);
  return s;
}
size_t integer(const V &v, size_t min, size_t max, const std::string &name) {
  if (v.kind != K::Number || !std::isfinite(v.n) ||
      v.n < static_cast<double>(min) || v.n > static_cast<double>(max) ||
      std::floor(v.n) != v.n)
    fail("invalid integer " + name);
  return static_cast<size_t>(v.n);
}
size_t number(const V &attrs, const std::string &name) {
  return static_cast<size_t>(attrs.dict.at(name).n);
}
void metadata_value(const V &v, unsigned depth = 0,
                    size_t *supplied = nullptr) {
  size_t local = 0;
  size_t *nodes = supplied ? supplied : &local;
  if (++*nodes > 512)
    fail("metadata value-count limit");
  if (depth > 16)
    fail("metadata nesting limit");
  switch (v.kind) {
  case K::Null:
  case K::Bool:
    break;
  case K::Number:
    if (!std::isfinite(v.n))
      fail("nonfinite metadata");
    break;
  case K::String:
    utf8(v.s);
    break;
  case K::List:
    if (v.list.size() > 256)
      fail("metadata list limit");
    for (const auto &item : v.list)
      metadata_value(item, depth + 1, nodes);
    break;
  case K::Dict:
    if (v.dict.size() > 256)
      fail("metadata key limit");
    for (const auto &item : v.dict) {
      utf8(item.first);
      metadata_value(item.second, depth + 1, nodes);
    }
    break;
  default:
    fail("metadata requires JSON-compatible data");
  }
}
std::string metadata(const V &value) {
  if (value.kind != K::Dict)
    fail("metadata must be a dictionary");
  metadata_value(value);
  auto s = json_stringify(value);
  if (s.size() > 16384)
    fail("metadata byte limit");
  return s;
}
std::string normalize(const std::string &raw) {
  utf8(raw);
  std::string out;
  out.reserve(raw.size());
  size_t i = raw.compare(0, 3, "\xef\xbb\xbf") == 0 ? 3 : 0;
  for (; i < raw.size(); ++i)
    if (raw[i] == '\r') {
      out += '\n';
      if (i + 1 < raw.size() && raw[i + 1] == '\n')
        ++i;
    } else
      out += raw[i];
  return out;
}
V document(const std::string &raw, const std::string &source, const V &meta) {
  if (raw.size() > 8388608)
    fail("document exceeds 8 MiB");
  metadata(meta);
  V out = dict();
  auto content = normalize(raw);
  out.dict = {{"text", str(content)},
              {"source", str(source)},
              {"metadata", meta},
              {"sha256", str(modules_sha256(content))},
              {"source_sha256", str(modules_sha256(raw))},
              {"bytes", num(content.size())},
              {"state", str(content.empty() ? "empty" : "ready")},
              {"locator_space", str("normalized_utf8_bytes")}};
  return out;
}
void validate_document(const V &doc, size_t max) {
  if (doc.kind != K::Dict)
    fail("expected a document record");
  auto s = text(get(doc, "text"), "document text", max, true);
  utf8(s);
  label(get(doc, "source"), "source", 4096);
  metadata(get(doc, "metadata"));
  if (get(doc, "sha256").kind != K::String ||
      get(doc, "sha256").s != modules_sha256(s))
    fail("document content hash mismatch");
  const auto hash = text(get(doc, "source_sha256"), "source hash", 64);
  if (hash.size() != 64 ||
      hash.find_first_not_of("0123456789abcdef") != std::string::npos)
    fail("invalid source hash");
  if (get(doc, "locator_space").s != "normalized_utf8_bytes" ||
      integer(get(doc, "bytes"), 0, 8388608, "document bytes") != s.size())
    fail("invalid document provenance");
}
const V &attributes(const V &v, K expected) {
  if (v.kind != expected || !v.rag_profile)
    fail("wrong resource profile");
  return v.rag_profile->attributes;
}
std::string fingerprint(const V &attrs) {
  const auto &embed = get(attrs, "embedding");
  if (embed.kind != K::Embedding || !embed.embedding)
    fail("collection requires an embedding profile");
  const auto &e = embed.embedding->attributes;
  V identity = dict();
  for (const auto *key : {"provider", "model", "dimensions", "revision",
                          "base_url", "base_url_env"}) {
    auto it = e.find(key);
    if (it != e.end())
      identity.dict[key] = it->second;
  }
  identity.dict["metric"] = get(attrs, "metric");
  identity.dict["chunk_max_bytes"] = get(attrs, "chunk_max_bytes");
  identity.dict["overlap_max_bytes"] = get(attrs, "overlap_max_bytes");
  identity.dict["strategy"] = str("utf8-fixed-bytes-v1");
  identity.dict["format"] = num(1);
  // Canonical serialization: ordinary dictionaries are unordered.
  std::vector<std::string> keys;
  for (const auto &item : identity.dict)
    keys.push_back(item.first);
  std::sort(keys.begin(), keys.end());
  std::string bytes;
  for (const auto &key : keys)
    bytes += json_stringify(str(key)) + ":" +
             json_stringify(identity.dict.at(key)) + "\n";
  return modules_sha256(bytes);
}
V chunks(const V &doc, const V &cfg, const ExecutionControl &control) {
  validate_document(doc, number(cfg, "max_document_bytes"));
  V out = list();
  const auto &s = get(doc, "text").s;
  const auto max = number(cfg, "chunk_max_bytes"),
             overlap = number(cfg, "overlap_max_bytes");
  size_t emitted_bytes = 0;
  for (size_t start = 0; start < s.size();) {
    control.check();
    size_t end = std::min(s.size(), start + max);
    while (end < s.size() &&
           (static_cast<unsigned char>(s[end]) & 0xc0) == 0x80)
      --end;
    if (end <= start)
      fail("chunk budget cannot contain UTF-8 scalar");
    if (out.list.size() >= 8192)
      fail("per-document chunk-count limit");
    emitted_bytes += (end - start) + get(doc, "source").s.size() + 512;
    if (emitted_bytes > 16777216)
      fail("per-document chunk-output byte limit");
    V chunk = dict();
    auto piece = s.substr(start, end - start);
    chunk.dict = {{"text", str(piece)},
                  {"start_byte", num(start)},
                  {"end_byte", num(end)},
                  {"index", num(out.list.size())},
                  {"sha256", str(modules_sha256(piece))},
                  {"source", get(doc, "source")},
                  {"document_sha256", get(doc, "sha256")},
                  {"source_sha256", get(doc, "source_sha256")}};
    out.list.push_back(std::move(chunk));
    if (out.list.size() > number(cfg, "max_chunks"))
      fail("document chunk budget exceeded");
    if (end == s.size())
      break;
    size_t next = end - std::min(overlap, end - start);
    while (next < end && (static_cast<unsigned char>(s[next]) & 0xc0) == 0x80)
      ++next;
    start = next > start ? next : end;
  }
  return out;
}
struct Statement {
  sqlite3_stmt *p = nullptr;
  Statement(sqlite3 *db, const char *sql) {
    if (sqlite3_prepare_v2(db, sql, -1, &p, nullptr) != SQLITE_OK)
      fail("invalid/unavailable collection schema");
  }
  ~Statement() { sqlite3_finalize(p); }
  void bind(int index, const std::string &s) {
    if (sqlite3_bind_text(p, index, s.data(), static_cast<int>(s.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK)
      fail("bind failed");
  }
  void bind(int index, size_t n) {
    if (sqlite3_bind_int64(p, index, static_cast<sqlite3_int64>(n)) !=
        SQLITE_OK)
      fail("bind failed");
  }
  int step() {
    int rc = sqlite3_step(p);
    if (rc != SQLITE_ROW && rc != SQLITE_DONE)
      fail("collection SQL operation failed (busy, corrupt, interrupted or "
           "storage limit)");
    return rc;
  }
  void done() {
    if (step() != SQLITE_DONE)
      fail("unexpected SQL result");
  }
  std::string string(int i, size_t max = 8388608) {
    int n = sqlite3_column_bytes(p, i);
    if (n < 0 || static_cast<size_t>(n) > max)
      fail("stored text budget exceeded");
    auto *raw = sqlite3_column_text(p, i);
    return raw ? std::string(reinterpret_cast<const char *>(raw),
                             static_cast<size_t>(n))
               : "";
  }
  size_t count(int i) {
    auto n = sqlite3_column_int64(p, i);
    if (n < 0 || n > 9007199254740991LL)
      fail("invalid stored count");
    return static_cast<size_t>(n);
  }
};
void sql(sqlite3 *db, const char *s) {
  const int code = sqlite3_exec(db, s, nullptr, nullptr, nullptr);
  if (code != SQLITE_OK)
    fail("collection transaction/schema operation failed: " +
         std::to_string(code) + " " + sqlite3_errstr(code));
}
struct Transaction {
  sqlite3 *db;
  bool committed = false;
  explicit Transaction(sqlite3 *p, bool write = true) : db(p) {
    sql(db, write ? "BEGIN IMMEDIATE" : "BEGIN");
  }
  ~Transaction() {
    if (!committed)
      sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
  }
  void commit() {
    sql(db, "COMMIT");
    committed = true;
  }
};
std::string vector_blob(const V &value, size_t dimensions) {
  if (value.kind != K::List || value.list.size() != dimensions)
    fail("invalid returned vector shape");
  static_assert(sizeof(float) == 4, "float32 required");
  std::string out;
  out.reserve(dimensions * 4);
  for (const auto &v : value.list) {
    float f = static_cast<float>(v.n);
    uint32_t bits;
    std::memcpy(&bits, &f, 4);
    for (unsigned b = 0; b < 4; ++b)
      out += static_cast<char>((bits >> (8 * b)) & 255);
  }
  return out;
}
std::vector<double> vector_read(const void *raw, int bytes, size_t dimensions) {
  if (!raw || bytes != static_cast<int>(dimensions * 4))
    fail("stored vector shape mismatch");
  const auto *p = static_cast<const unsigned char *>(raw);
  std::vector<double> out;
  out.reserve(dimensions);
  double norm = 0;
  for (size_t i = 0; i < dimensions; ++i) {
    uint32_t bits = 0;
    for (unsigned b = 0; b < 4; ++b)
      bits |= static_cast<uint32_t>(p[i * 4 + b]) << (8 * b);
    float f;
    std::memcpy(&f, &bits, 4);
    if (!std::isfinite(f))
      fail("stored vector is nonfinite");
    out.push_back(f);
    norm += static_cast<double>(f) * f;
  }
  if (norm == 0)
    fail("stored vector has zero norm");
  return out;
}
bool scalar_equal(const V &a, const V &b) {
  if (a.kind != b.kind)
    return false;
  switch (a.kind) {
  case K::Null:
    return true;
  case K::Bool:
    return a.b == b.b;
  case K::String:
    return a.s == b.s;
  case K::Number:
    return a.n == b.n;
  default:
    return false;
  }
}
void filter_schema(const V &filter) {
  if (filter.kind != K::Dict || filter.dict.size() > 16)
    fail("filter requires at most 16 scalar equality fields");
  for (const auto &field : filter.dict) {
    label(str(field.first), "filter key", 256);
    if (field.first[0] == '$' || field.second.kind == K::List ||
        field.second.kind == K::Dict)
      fail("only top-level scalar equality filters are supported");
    metadata_value(field.second);
  }
}
bool matches(const V &meta, const V &filter) {
  for (const auto &field : filter.dict) {
    auto it = meta.dict.find(field.first);
    if (it == meta.dict.end() || !scalar_equal(it->second, field.second))
      return false;
  }
  return true;
}
} // namespace

class RagStore {
public:
  V profile, client;
  std::weak_ptr<int> runtime;
  uintptr_t owner;
  sqlite3 *db = nullptr;
  std::timed_mutex mutex;
  std::shared_ptr<std::atomic<bool>> closed =
      std::make_shared<std::atomic<bool>>(false);
  RagStore(V p, V c, const std::shared_ptr<int> &r, uintptr_t o)
      : profile(std::move(p)), client(std::move(c)), runtime(r), owner(o) {}
  ~RagStore() { close(); }
  bool close() {
    bool first = !closed->exchange(true);
    std::lock_guard<std::timed_mutex> guard(mutex);
    if (db) {
      sqlite3_close_v2(db);
      db = nullptr;
    }
    return first;
  }
};
namespace {
struct Guard {
  RagStore &store;
  ExecutionControl control;
  std::unique_lock<std::timed_mutex> lock;
  Guard(RagStore &s, const ExecutionControl &inherited)
      : store(s), control(inherited.linked_cancel(s.closed)),
        lock(s.mutex, std::defer_lock) {
    while (!lock.try_lock_for(std::chrono::milliseconds(5)))
      control.check();
    if (store.closed->load() || !store.db)
      fail("collection handle is closed");
    control.check();
    sqlite3_busy_handler(
        store.db,
        [](void *raw, int attempts) -> int {
          if (attempts >= 200)
            return 0;
          try {
            auto *control = static_cast<ExecutionControl *>(raw);
            control->check();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            control->check();
            return 1;
          } catch (...) {
            return 0;
          }
        },
        &control);
    sqlite3_progress_handler(
        s.db, 1000,
        [](void *p) -> int {
          try {
            static_cast<ExecutionControl *>(p)->check();
            return 0;
          } catch (...) {
            return 1;
          }
        },
        &control);
  }
  ~Guard() {
    if (store.db)
      sqlite3_progress_handler(store.db, 0, nullptr, nullptr);
    if (store.db)
      sqlite3_busy_handler(store.db, nullptr, nullptr);
  }
};
size_t generation(RagStore &s) {
  Statement q(s.db, "SELECT generation FROM manifest WHERE id=1");
  if (q.step() != SQLITE_ROW)
    fail("missing collection manifest");
  return q.count(0);
}
std::pair<size_t, size_t> counts(RagStore &s) {
  Statement q(
      s.db,
      "SELECT (SELECT count(*) FROM documents),(SELECT count(*) FROM chunks)");
  if (q.step() != SQLITE_ROW)
    fail("invalid collection counts");
  return {q.count(0), q.count(1)};
}
void check_limits(RagStore &s) {
  auto n = counts(s);
  const auto &cfg = s.profile.rag_profile->attributes;
  if (n.first > number(cfg, "max_documents") ||
      n.second > number(cfg, "max_chunks"))
    fail("stored collection exceeds configured limits");
}
void advance(RagStore &s) {
  sql(s.db, "UPDATE manifest SET generation=generation+1 WHERE id=1");
}
V receipt(RagStore &s, const std::string &id, bool changed) {
  V r = dict();
  r.dict = {{"document_id", str(id)},
            {"changed", V::from(changed)},
            {"generation", num(generation(s))},
            {"search_ready", V::from(true)}};
  return r;
}
std::string canonical(const V &value) {
  if (value.kind == K::Dict) {
    std::vector<std::string> keys;
    for (const auto &item : value.dict)
      keys.push_back(item.first);
    std::sort(keys.begin(), keys.end());
    std::string out = "{";
    for (const auto &key : keys) {
      if (out.size() > 1)
        out += ",";
      out += json_stringify(str(key)) + ":" + canonical(value.dict.at(key));
    }
    return out + "}";
  }
  if (value.kind == K::List) {
    std::string out = "[";
    for (const auto &item : value.list) {
      if (out.size() > 1)
        out += ",";
      out += canonical(item);
    }
    return out + "]";
  }
  return json_stringify(value);
}
std::string doc_fingerprint(const V &doc) {
  return modules_sha256(
      get(doc, "sha256").s + "\n" + get(doc, "source_sha256").s + "\n" +
      get(doc, "source").s + "\n" + canonical(get(doc, "metadata")));
}
} // namespace
RagRuntime::RagRuntime() = default;
RagRuntime::~RagRuntime() {
  for (auto &weak : stores)
    if (auto s = weak.lock())
      s->close();
}
void RagRuntime::release_owner(uintptr_t owner) noexcept {
  try {
    std::lock_guard<std::mutex> guard(mutex);
    for (auto &weak : stores)
      if (auto s = weak.lock())
        if (s->owner == owner)
          s->close();
  } catch (...) {
  }
}
V RagRuntime::profile(K kind, const std::string &name, const V &raw) {
  if (raw.kind != K::Dict)
    fail("resource attributes must be a dictionary");
  V attrs = raw;
  const bool collection = kind == K::Collection;
  if (!collection && kind != K::Context)
    fail("invalid resource kind");
  const std::set<std::string> allowed =
      collection ? std::set<std::string>{"embedding",
                                         "path",
                                         "metric",
                                         "chunk_max_bytes",
                                         "overlap_max_bytes",
                                         "max_document_bytes",
                                         "max_documents",
                                         "max_chunks",
                                         "max_store_bytes",
                                         "operation_timeout"}
                 : std::set<std::string>{"collection",
                                         "top_k",
                                         "max_candidates",
                                         "max_bytes",
                                         "max_metadata_bytes",
                                         "min_score",
                                         "on_empty"};
  for (const auto &field : attrs.dict)
    if (!allowed.count(field.first))
      fail("unsupported resource attribute '" + field.first + "'");
  auto limit = [&](const std::string &key, size_t def, size_t min, size_t max) {
    auto it = attrs.dict.find(key);
    attrs.dict[key] =
        num(it == attrs.dict.end() ? def : integer(it->second, min, max, key));
  };
  if (collection) {
    if (get(attrs, "embedding").kind != K::Embedding)
      fail("collection requires named embedding");
    label(get(attrs, "path"), "collection path", 4096);
    if (!attrs.dict.count("metric"))
      attrs.dict["metric"] = str("cosine");
    if (get(attrs, "metric").s != "cosine")
      fail("only cosine is supported");
    limit("chunk_max_bytes", 2048, 4, 65536);
    limit("overlap_max_bytes", 256, 0, 65535);
    if (number(attrs, "overlap_max_bytes") >= number(attrs, "chunk_max_bytes"))
      fail("overlap must be smaller than chunk size");
    limit("max_document_bytes", 8388608, 1, 8388608);
    limit("max_documents", 10000, 1, 100000);
    limit("max_chunks", 100000, 1, 100000);
    limit("max_store_bytes", 268435456, 65536, 536870912);
    if (!attrs.dict.count("operation_timeout"))
      attrs.dict["operation_timeout"] = V::from(30.0);
    const auto &timeout = get(attrs, "operation_timeout");
    if (timeout.kind != K::Number || !std::isfinite(timeout.n) ||
        timeout.n < 0.001 || timeout.n > 3600)
      fail("invalid collection operation_timeout");
  } else {
    attributes(get(attrs, "collection"), K::Collection);
    limit("top_k", 5, 1, 128);
    limit("max_candidates", 64, 1, 512);
    if (number(attrs, "top_k") > number(attrs, "max_candidates"))
      fail("top_k exceeds max_candidates");
    limit("max_bytes", 12000, 1, 1048576);
    limit("max_metadata_bytes", 8192, 2, 1048576);
    if (!attrs.dict.count("min_score"))
      attrs.dict["min_score"] = V::from(-1.0);
    const auto &min = get(attrs, "min_score");
    if (min.kind != K::Number || !std::isfinite(min.n) || min.n < -1 ||
        min.n > 1)
      fail("invalid minimum score");
    if (!attrs.dict.count("on_empty"))
      attrs.dict["on_empty"] = str("return_empty");
    const auto &empty = get(attrs, "on_empty");
    if (empty.kind != K::String ||
        (empty.s != "error" && empty.s != "return_empty"))
      fail("invalid empty-context policy");
  }
  auto p = std::make_shared<RagProfile>();
  p->name = name;
  p->attributes = std::move(attrs);
  V out;
  out.kind = kind;
  out.rag_profile = std::move(p);
  return out;
}
V RagRuntime::call(const std::string &module, const std::string &op,
                   const std::vector<V> &args, EmbeddingRuntime &embeddings,
                   std::shared_ptr<const ExecutionControl> inherited,
                   uintptr_t owner) {
  ExecutionControl parent = inherited ? *inherited : ExecutionControl();
  parent.check();
  if (module == "document") {
    if (op == "from_text") {
      if (args.size() < 2 || args.size() > 3)
        fail("from_text requires text, source[, metadata]");
      return document(text(args[0], "document text", 8388608, true),
                      label(args[1], "source", 4096),
                      args.size() == 3 ? args[2] : dict());
    }
    if (op == "read") {
      if (args.empty() || args.size() > 2)
        fail("read requires path[, maximum bytes]");
      auto path = label(args[0], "document path", 4096);
      size_t max = args.size() == 2 ? integer(args[1], 1, 8388608, "read bytes")
                                    : 8388608;
      fs::path native = fs::u8path(path);
      auto ext = native.extension().u8string();
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
      });
      if (ext != ".txt" && ext != ".md" && ext != ".csv" && ext != ".json" &&
          ext != ".log" && ext != ".rst")
        fail("reader supports UTF-8 txt/md/csv/json/log/rst; extract other "
             "formats explicitly then use from_text");
      std::error_code ec;
      if (!fs::is_regular_file(native, ec) || ec)
        fail("document must be a regular local file");
      if (fs::file_size(native, ec) > max || ec)
        fail("document file exceeds read budget");
      std::ifstream input(native, std::ios::binary);
      if (!input)
        fail("cannot read document");
      std::string raw;
      char buffer[8192];
      while (input) {
        parent.check();
        input.read(buffer, sizeof(buffer));
        raw.append(buffer, static_cast<size_t>(input.gcount()));
        if (raw.size() > max)
          fail("growing document exceeds read budget");
      }
      if (!input.eof())
        fail("document read failed");
      return document(raw, path, dict());
    }
    if (op == "chunk") {
      if (args.size() != 2)
        fail("chunk requires document and collection profile");
      return chunks(args[0], attributes(args[1], K::Collection), parent);
    }
    fail("unknown document operation");
  }
  if (module == "context") {
    if (op != "build" || args.size() != 2)
      fail("context->build requires profile and result set");
    const auto &cfg = attributes(args[0], K::Context);
    const auto &collection = attributes(get(cfg, "collection"), K::Collection);
    const auto &result = args[1];
    if (result.kind != K::Dict ||
        get(result, "fingerprint").s != fingerprint(collection) ||
        get(result, "metric").s != "cosine" ||
        get(result, "hits").kind != K::List)
      fail("incompatible result set");
    integer(get(result, "generation"), 0, 9007199254740991ULL,
            "result generation");
    const auto &hits = get(result, "hits");
    if (hits.list.size() > number(cfg, "max_candidates"))
      fail("result candidate budget exceeds context policy");
    V sources = list(), omitted = dict();
    size_t duplicate = 0, budget = 0, score = 0, top = 0, metadata_bytes = 2;
    std::set<std::string> seen;
    std::string rendered;
    for (const auto &hit : hits.list) {
      parent.check();
      if (hit.kind != K::Dict)
        fail("invalid result hit");
      const auto &value = get(hit, "score");
      if (value.kind != K::Number || !std::isfinite(value.n) ||
          value.n < -1.000001 || value.n > 1.000001)
        fail("invalid result score");
      if (value.n < get(cfg, "min_score").n) {
        ++score;
        continue;
      }
      auto content = text(get(hit, "text"), "hit text", 65536);
      utf8(content);
      auto hash = text(get(hit, "sha256"), "chunk hash", 64);
      if (hash != modules_sha256(content))
        fail("hit hash mismatch");
      for (const auto *hash_key : {"document_sha256", "source_sha256"}) {
        auto hash_value = text(get(hit, hash_key), hash_key, 64);
        if (hash_value.size() != 64 ||
            hash_value.find_first_not_of("0123456789abcdef") !=
                std::string::npos)
          fail("invalid hit source/content hash");
      }
      auto source = label(get(hit, "source"), "source", 4096),
           id = label(get(hit, "document_id"), "document id", 256);
      auto begin = integer(get(hit, "start_byte"), 0, 8388608, "start byte"),
           end = integer(get(hit, "end_byte"), 0, 8388608, "end byte");
      if (end < begin || end - begin != content.size())
        fail("invalid hit byte provenance");
      metadata(get(hit, "metadata"));
      if (seen.count(hash)) {
        ++duplicate;
        continue;
      }
      if (sources.list.size() >= number(cfg, "top_k")) {
        ++top;
        continue;
      }
      auto marker = "[S" + std::to_string(sources.list.size() + 1) + "]";
      V entry = dict();
      entry.dict = {{"marker", str(marker)},
                    {"source", str(source)},
                    {"document_id", str(id)},
                    {"start_byte", num(begin)},
                    {"end_byte", num(end)},
                    {"sha256", str(hash)},
                    {"metadata", get(hit, "metadata")},
                    {"score", value},
                    {"locator_space", str("normalized_utf8_bytes")},
                    {"document_sha256", get(hit, "document_sha256")},
                    {"source_sha256", get(hit, "source_sha256")}};
      auto source_bytes =
          json_stringify(entry).size() + (sources.list.empty() ? 0 : 1);
      auto block = marker + " source=" + json_stringify(str(source)) +
                   " document=" + json_stringify(str(id)) +
                   " bytes=" + std::to_string(begin) + ":" +
                   std::to_string(end) + " sha256=" + hash + "\n" + content +
                   "\n";
      if (block.size() > number(cfg, "max_bytes") - rendered.size() ||
          source_bytes > number(cfg, "max_metadata_bytes") - metadata_bytes) {
        ++budget;
        continue;
      }
      rendered += block;
      metadata_bytes += source_bytes;
      seen.insert(hash);
      sources.list.push_back(std::move(entry));
    }
    if (sources.list.empty() && get(cfg, "on_empty").s == "error")
      fail("no evidence fits context policy");
    omitted.dict = {{"deduplicated", num(duplicate)},
                    {"budget", num(budget)},
                    {"score", num(score)},
                    {"top_k", num(top)}};
    V packet = dict();
    packet.dict = {{"state", str(sources.list.empty() ? "empty" : "ready")},
                   {"text", str(rendered)},
                   {"sources", sources},
                   {"bytes", num(rendered.size())},
                   {"source_metadata_bytes", num(metadata_bytes)},
                   {"omitted", omitted},
                   {"generation", get(result, "generation")},
                   {"token_count", V::null()},
                   {"fingerprint", get(result, "fingerprint")}};
    return packet;
  }
  if (module != "collection")
    fail("unknown RAG module");
  if (op == "validate") {
    if (args.size() != 1)
      fail("validate requires collection profile");
    attributes(args[0], K::Collection);
    return V::from(true);
  }
  if (op == "create" || op == "open") {
    if (args.size() != 2)
      fail("create/open require collection profile and embedding client");
    const auto &cfg = attributes(args[0], K::Collection);
    auto operation =
        parent.child(get(cfg, "operation_timeout").n, "collection open");
    try {
      operation.check();
      if (!embeddings.matches_profile(args[1], get(cfg, "embedding")))
        fail("client must be open and belong to the selected embedding "
             "profile/runtime");
      auto directory =
          fs::absolute(fs::u8path(get(cfg, "path").s)).lexically_normal();
      std::error_code ec;
      if (op == "create") {
        if (!fs::create_directory(directory, ec) || ec)
          fail("create requires a new collection directory and an existing "
               "parent");
      } else if (!fs::is_directory(directory, ec) || ec)
        fail("open requires an existing collection directory");
      auto path = directory / "collection.sqlite";
      if (op == "open" && (!fs::is_regular_file(path, ec) || ec))
        fail("missing collection file");
      if (op == "open" &&
          (fs::file_size(path, ec) > number(cfg, "max_store_bytes") || ec))
        fail("collection exceeds file budget");
      auto store =
          std::make_shared<RagStore>(args[0], args[1], identity, owner);
      if (sqlite3_open_v2(path.u8string().c_str(), &store->db,
                          SQLITE_OPEN_READWRITE |
                              (op == "create" ? SQLITE_OPEN_CREATE : 0) |
                              SQLITE_OPEN_FULLMUTEX,
                          nullptr) != SQLITE_OK)
        fail("cannot open collection storage");
      sqlite3_limit(store->db, SQLITE_LIMIT_LENGTH, 16777216);
      sqlite3_limit(store->db, SQLITE_LIMIT_SQL_LENGTH, 8192);
      sql(store->db,
          "PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON; PRAGMA "
          "synchronous=FULL;");
      if (op == "create")
        sql(store->db, "PRAGMA journal_mode=DELETE");
      else {
        Statement mode(store->db, "PRAGMA journal_mode");
        if (mode.step() != SQLITE_ROW || mode.string(0, 32) != "delete")
          fail("unsupported collection journal mode; no migration performed");
      }
      {
        Statement page_size(store->db, "PRAGMA page_size");
        if (page_size.step() != SQLITE_ROW || page_size.count(0) != 4096)
          fail("unsupported collection page size");
      }
      auto pages = std::to_string(number(cfg, "max_store_bytes") / 4096);
      sql(store->db, ("PRAGMA max_page_count=" + pages).c_str());

      Guard guard(*store, operation);
      if (op == "create") {
        Transaction tx(store->db);
        sql(store->db,
            "CREATE TABLE manifest(id INTEGER PRIMARY KEY CHECK(id=1),version "
            "INTEGER NOT NULL,fingerprint TEXT NOT NULL,generation INTEGER NOT "
            "NULL); CREATE TABLE documents(id TEXT PRIMARY KEY,identity TEXT "
            "NOT "
            "NULL,source TEXT NOT NULL,metadata TEXT NOT NULL,content_sha256 "
            "TEXT NOT NULL,source_sha256 TEXT NOT NULL); CREATE TABLE "
            "chunks(doc TEXT NOT NULL REFERENCES documents(id) ON DELETE "
            "CASCADE,idx INTEGER NOT NULL,start INTEGER NOT NULL,end INTEGER "
            "NOT "
            "NULL,text TEXT NOT NULL,vector BLOB NOT NULL,chunk_hash TEXT NOT "
            "NULL,vector_hash TEXT NOT NULL,PRIMARY "
            "KEY(doc,idx)); CREATE INDEX chunks_content_hash ON "
            "chunks(chunk_hash);");
        Statement put(store->db, "INSERT INTO manifest VALUES(1,1,?,0)");
        put.bind(1, fingerprint(cfg));
        put.done();
        tx.commit();
      } else {
        Statement schema(store->db,
                         "SELECT count(*) FROM sqlite_master WHERE name IN "
                         "('manifest','documents','chunks') AND type='table'");
        if (schema.step() != SQLITE_ROW || schema.count(0) != 3)
          fail("invalid collection schema");
        Statement q(store->db,
                    "SELECT version,fingerprint FROM manifest WHERE id=1");
        if (q.step() != SQLITE_ROW || q.count(0) != 1 ||
            q.string(1, 64) != fingerprint(cfg))
          fail("incompatible collection version/profile/chunking strategy");
        check_limits(*store);
        {
          Statement foreign(store->db, "PRAGMA foreign_key_check");
          if (foreign.step() != SQLITE_DONE)
            fail("collection has orphan chunks");
        }
        Statement integrity(store->db, "PRAGMA quick_check(1)");
        if (integrity.step() != SQLITE_ROW || integrity.string(0, 128) != "ok")
          fail("collection integrity check failed");
      }
      std::lock_guard<std::mutex> registry(mutex);
      stores.erase(std::remove_if(stores.begin(), stores.end(),
                                  [](const auto &weak) {
                                    auto s = weak.lock();
                                    return !s || s->closed->load();
                                  }),
                   stores.end());
      if (stores.size() >= 128)
        fail("collection handle limit exceeded");
      stores.push_back(store);
      V out;
      out.kind = K::CollectionHandle;
      out.rag_store = std::move(store);
      operation.check();
      return out;
    } catch (const fs::filesystem_error &) {
      parent.check();
      operation.check();
      fail("collection filesystem operation failed");
    } catch (const std::exception &) {
      parent.check();
      operation.check();
      throw;
    }
  }
  const size_t arity = op == "upsert"   ? 3
                       : op == "search" ? 3
                       : op == "remove" ? 2
                                        : 1;
  if ((op == "search" ? (args.size() != 3 && args.size() != 4)
                      : args.size() != arity) ||
      args.empty() || args[0].kind != K::CollectionHandle || !args[0].rag_store)
    fail("invalid collection arguments");
  auto store = args[0].rag_store;
  if (store->runtime.lock() != identity)
    fail("collection belongs to another runtime");
  if (op == "close") {
    if (store->owner != owner)
      fail("only the creating owner may close collection");
    return V::from(store->close());
  }
  if (op == "is_open")
    return V::from(!store->closed->load());
  if (op != "status" && op != "remove" && op != "upsert" && op != "search")
    fail("unknown collection operation");
  const auto &cfg = store->profile.rag_profile->attributes;
  auto control =
      parent.child(get(cfg, "operation_timeout").n, "collection operation")
          .linked_cancel(store->closed);
  try {
    if (op == "status") {
      Guard guard(*store, control);
      Transaction snapshot(store->db, false);
      check_limits(*store);
      auto n = counts(*store);
      V out = dict();
      out.dict = {{"documents", num(n.first)},
                  {"chunks", num(n.second)},
                  {"generation", num(generation(*store))},
                  {"search_ready", V::from(true)},
                  {"fingerprint", str(fingerprint(cfg))},
                  {"engine", str("sqlite-exact-cosine")},
                  {"revision_verified", V::from(false)},
                  {"metric", str("cosine")}};
      control.check();
      snapshot.commit();
      return out;
    }
    if (op == "remove") {
      auto id = label(args[1], "document id", 256);
      Guard guard(*store, control);
      Transaction tx(store->db);
      Statement q(store->db, "DELETE FROM documents WHERE id=?");
      q.bind(1, id);
      q.done();
      bool changed = sqlite3_changes(store->db) != 0;
      if (changed)
        advance(*store);
      control.check();
      tx.commit();
      return receipt(*store, id, changed);
    }
    if (op == "upsert") {
      auto id = label(args[1], "document id", 256);
      validate_document(args[2], number(cfg, "max_document_bytes"));
      const auto docid = doc_fingerprint(args[2]);
      auto pieces = chunks(args[2], cfg, control);
      const auto &ep = get(cfg, "embedding").embedding->attributes;
      const auto dimensions = static_cast<size_t>(ep.at("dimensions").n);
      if (pieces.list.size() * dimensions * 4 > 67108864)
        fail("per-document vector byte budget exceeded");
      std::vector<std::string> vectors(pieces.list.size());
      size_t embedding_requests = 0, embedded_chunks = 0;
      double token_total = 0;
      bool usage_known = true;
      auto ingestion_receipt = [&](bool changed) {
        V out = receipt(*store, id, changed);
        out.dict["embedded_chunks"] = num(embedded_chunks);
        out.dict["reused_chunks"] = num(pieces.list.size() - embedded_chunks);
        out.dict["embedding_requests"] = num(embedding_requests);
        out.dict["embedding_input_tokens"] =
            usage_known ? V::from(token_total) : V::null();
        return out;
      };
      size_t observed = 0;
      {
        Guard guard(*store, control);
        Transaction snapshot(store->db, false);
        check_limits(*store);
        Statement old(store->db, "SELECT identity FROM documents WHERE id=?");
        old.bind(1, id);
        if (old.step() == SQLITE_ROW && old.string(0, 64) == docid)
          return ingestion_receipt(false);
        auto existing = counts(*store);
        Statement old_count(store->db,
                            "SELECT count(*) FROM chunks WHERE doc=?");
        old_count.bind(1, id);
        if (old_count.step() != SQLITE_ROW)
          fail("invalid chunk count");
        Statement present(store->db,
                          "SELECT count(*) FROM documents WHERE id=?");
        present.bind(1, id);
        if (present.step() != SQLITE_ROW)
          fail("invalid document count");
        if (existing.first + 1 - present.count(0) >
                number(cfg, "max_documents") ||
            existing.second - old_count.count(0) + pieces.list.size() >
                number(cfg, "max_chunks"))
          fail("collection capacity exceeded before embedding");
        observed = generation(*store);
        std::unordered_map<std::string, std::string> cache;
        for (size_t i = 0; i < pieces.list.size(); ++i) {
          control.check();
          const auto &piece = pieces.list[i];
          const auto hash = get(piece, "sha256").s;
          auto cached = cache.find(hash);
          if (cached != cache.end()) {
            vectors[i] = cached->second;
            continue;
          }
          Statement known(store->db, "SELECT vector,vector_hash FROM chunks "
                                     "WHERE chunk_hash=? AND text=? LIMIT 1");
          known.bind(1, hash);
          known.bind(2, get(piece, "text").s);
          if (known.step() == SQLITE_ROW) {
            auto bytes = sqlite3_column_bytes(known.p, 0);
            const auto *raw =
                static_cast<const char *>(sqlite3_column_blob(known.p, 0));
            if (!raw || bytes != static_cast<int>(dimensions * 4))
              fail("cached vector shape mismatch");
            std::string blob(raw, static_cast<size_t>(bytes));
            if (modules_sha256(blob) != known.string(1, 64))
              fail("cached vector checksum mismatch");
            vector_read(blob.data(), bytes, dimensions);
            cache.emplace(hash, blob);
            vectors[i] = std::move(blob);
          }
        }
        // Read-only snapshot closes before any provider work.
        // Active read statements are finalized at this scope's end.
      }
      // No SQLite transaction or store lock is held across provider/network
      // calls.
      size_t batch_max = std::min(
          static_cast<size_t>(ep.at("max_batch_items").n), 262144 / dimensions);
      size_t input_max = static_cast<size_t>(ep.at("max_input_bytes").n);
      std::unordered_map<std::string, std::vector<size_t>> groups;
      std::vector<size_t> pending;
      for (size_t i = 0; i < pieces.list.size(); ++i)
        if (vectors[i].empty()) {
          const auto hash = get(pieces.list[i], "sha256").s;
          auto &group = groups[hash];
          if (group.empty())
            pending.push_back(i);
          group.push_back(i);
        }
      for (size_t next = 0; next < pending.size();) {
        control.check();
        V batch = list();
        size_t bytes = 0;
        std::vector<size_t> indices;
        while (next < pending.size() && batch.list.size() < batch_max) {
          size_t i = pending[next];
          const auto &value = get(pieces.list[i], "text");
          if (value.s.size() > input_max)
            fail("chunk exceeds embedding input budget");
          if (bytes + value.s.size() > input_max)
            break;
          bytes += value.s.size();
          batch.list.push_back(value);
          indices.push_back(i);
          ++next;
        }
        auto result =
            embeddings.call("encode", {store->client, batch},
                            std::make_shared<ExecutionControl>(control), owner);
        ++embedding_requests;
        embedded_chunks += indices.size();
        const auto &usage = get(get(result, "usage"), "input_tokens");
        if (usage.is_null() || token_total + usage.n > 9007199254740991.0)
          usage_known = false;
        else
          token_total += usage.n;
        const auto &returned = get(result, "vectors");
        for (size_t i = 0; i < indices.size(); ++i) {
          auto blob = vector_blob(returned.list[i], dimensions);
          const auto hash = get(pieces.list[indices[i]], "sha256").s;
          for (size_t duplicate : groups.at(hash))
            vectors[duplicate] = blob;
        }
      }
      Guard guard(*store, control);
      Transaction tx(store->db);
      if (generation(*store) != observed)
        fail("collection changed during embedding; retry explicitly");
      Statement remove(store->db, "DELETE FROM documents WHERE id=?");
      remove.bind(1, id);
      remove.done();
      Statement add(store->db, "INSERT INTO documents VALUES(?,?,?,?,?,?)");
      add.bind(1, id);
      add.bind(2, docid);
      add.bind(3, get(args[2], "source").s);
      add.bind(4, metadata(get(args[2], "metadata")));
      add.bind(5, get(args[2], "sha256").s);
      add.bind(6, get(args[2], "source_sha256").s);
      add.done();
      for (size_t i = 0; i < pieces.list.size(); ++i) {
        control.check();
        const auto &chunk = pieces.list[i];
        Statement add_chunk(store->db,
                            "INSERT INTO chunks VALUES(?,?,?,?,?,?,?,?)");
        add_chunk.bind(1, id);
        add_chunk.bind(2, i);
        add_chunk.bind(3, number(chunk, "start_byte"));
        add_chunk.bind(4, number(chunk, "end_byte"));
        add_chunk.bind(5, get(chunk, "text").s);
        if (sqlite3_bind_blob(add_chunk.p, 6, vectors[i].data(),
                              static_cast<int>(vectors[i].size()),
                              SQLITE_TRANSIENT) != SQLITE_OK)
          fail("vector bind failed");
        add_chunk.bind(7, get(chunk, "sha256").s);
        add_chunk.bind(8, modules_sha256(vectors[i]));
        add_chunk.done();
      }
      check_limits(*store);
      advance(*store);
      control.check();
      tx.commit();
      return ingestion_receipt(true);
    }
    const auto question = text(args[1], "query", 65536);
    utf8(question);
    const auto &policy = attributes(args[2], K::Context);
    if (fingerprint(attributes(get(policy, "collection"), K::Collection)) !=
        fingerprint(cfg))
      fail("context/collection profile mismatch");
    const V filter = args.size() == 4 ? args[3] : dict();
    filter_schema(filter);
    // Query generation is explicit; no generation-agent call occurs here.
    V input = list();
    input.list.push_back(str(question));
    auto encoded =
        embeddings.call("encode", {store->client, input},
                        std::make_shared<ExecutionControl>(control), owner);
    const auto &query = get(encoded, "vectors").list.at(0);
    double query_norm = 0;
    for (const auto &v : query.list)
      query_norm += v.n * v.n;
    Guard guard(*store, control);
    Transaction snapshot(store->db, false);
    check_limits(*store);
    const auto read_generation = generation(*store);
    Statement rows(
        store->db,
        "SELECT "
        "c.doc,c.idx,c.start,c.end,c.text,c.vector,d.source,d.metadata,d."
        "content_sha256,d.source_sha256,c.chunk_hash,c.vector_hash "
        "FROM chunks c JOIN documents d ON d.id=c.doc ORDER BY c.doc,c.idx");
    V hits = list();
    size_t examined = 0, matched = 0;
    auto better = [](const V &a, const V &b) {
      double x = get(a, "score").n, y = get(b, "score").n;
      if (x != y)
        return x > y;
      const auto &ai = get(a, "document_id").s;
      const auto &bi = get(b, "document_id").s;
      return ai != bi ? ai < bi : get(a, "index").n < get(b, "index").n;
    };
    while (rows.step() == SQLITE_ROW) {
      control.check();
      if (++examined > number(cfg, "max_chunks"))
        fail("scan budget exceeded");
      auto meta = http_parse_json_bounded(rows.string(7, 16384), 16384);
      metadata(meta);
      if (!matches(meta, filter))
        continue;
      ++matched;
      const auto blob_size = sqlite3_column_bytes(rows.p, 5);
      const auto *blob =
          static_cast<const char *>(sqlite3_column_blob(rows.p, 5));
      if (!blob || blob_size < 0 ||
          static_cast<size_t>(blob_size) != query.list.size() * 4 ||
          modules_sha256(std::string(blob, static_cast<size_t>(blob_size))) !=
              rows.string(11, 64))
        fail("stored vector checksum mismatch");
      auto vector =
          vector_read(sqlite3_column_blob(rows.p, 5),
                      sqlite3_column_bytes(rows.p, 5), query.list.size());
      double dot = 0, norm = 0;
      for (size_t i = 0; i < vector.size(); ++i) {
        dot += vector[i] * query.list[i].n;
        norm += vector[i] * vector[i];
      }
      double score = std::max(
          -1.0, std::min(1.0, dot / (std::sqrt(norm) * std::sqrt(query_norm))));
      V hit = dict();
      auto content = rows.string(4, number(cfg, "chunk_max_bytes"));
      utf8(content);
      if (modules_sha256(content) != rows.string(10, 64))
        fail("stored chunk checksum mismatch");
      hit.dict = {{"document_id", str(rows.string(0, 256))},
                  {"index", num(rows.count(1))},
                  {"start_byte", num(rows.count(2))},
                  {"end_byte", num(rows.count(3))},
                  {"text", str(content)},
                  {"score", V::from(score)},
                  {"sha256", str(modules_sha256(content))},
                  {"source", str(rows.string(6, 4096))},
                  {"metadata", std::move(meta)},
                  {"document_sha256", str(rows.string(8, 64))},
                  {"source_sha256", str(rows.string(9, 64))}};
      hits.list.push_back(std::move(hit));
      std::sort(hits.list.begin(), hits.list.end(), better);
      if (hits.list.size() > number(policy, "max_candidates"))
        hits.list.pop_back();
    }
    V out = dict();
    out.dict = {{"hits", std::move(hits)},
                {"generation", num(read_generation)},
                {"fingerprint", str(fingerprint(cfg))},
                {"metric", str("cosine")},
                {"score_direction", str("higher_is_better")},
                {"examined", num(examined)},
                {"matched", num(matched)},
                {"candidate_limit_reached",
                 V::from(matched > number(policy, "max_candidates"))},
                {"usage", get(encoded, "usage")},
                {"revision_verified", V::from(false)}};
    control.check();
    snapshot.commit();
    return out;
  } catch (const ExecutionInterrupted &) {
    parent.check();
    if (store->closed->load())
      fail("collection closed during operation");
    throw;
  } catch (const std::exception &) {
    parent.check();
    if (store->closed->load())
      fail("collection closed during operation");
    control.check();
    throw;
  }
}
} // namespace axon
