#include "native_driver.h"
#include "bson_codec.h"
#include "bulk_write.h"
#include "data_wire.h"
#include <chrono>
#include <cstdlib>
#include <exception>
#include <map>
#include <mongoc/mongoc.h>
#include <mutex>
#include <set>
namespace axon {
using namespace mongodb;
namespace {
V object() {
  V v;
  v.kind = V::Kind::Dict;
  return v;
}
V list() {
  V v;
  v.kind = V::Kind::List;
  return v;
}
[[noreturn]] void error(const std::string &op, const bson_error_t &e) {
  // Native messages may contain URI credentials or query values. Return safe
  // structured identifiers.
  fail(op + " failed (domain " + std::to_string(e.domain) + ", code " +
       std::to_string(e.code) + ")");
}
void check(std::shared_ptr<const ExecutionControl> control) {
  if (control)
    control->check();
}
struct CollectionDelete {
  void operator()(mongoc_collection_t *p) const {
    mongoc_collection_destroy(p);
  }
};
struct CursorDelete {
  void operator()(mongoc_cursor_t *p) const { mongoc_cursor_destroy(p); }
};
using Collection = std::unique_ptr<mongoc_collection_t, CollectionDelete>;
using Cursor = std::unique_ptr<mongoc_cursor_t, CursorDelete>;
void forbid_code(const V &v, bool aggregation) {
  if (v.kind == V::Kind::Dict) {
    for (const auto &i : v.dict) {
      if (i.first == "$where" || i.first == "$function" ||
          i.first == "$accumulator" ||
          (aggregation && (i.first == "$out" || i.first == "$merge")))
        fail("server code and write-producing aggregation are unsupported");
      forbid_code(i.second, aggregation);
    }
  } else if (v.kind == V::Kind::List)
    for (const auto &i : v.list)
      forbid_code(i, aggregation);
}
void ordered_keys(bson_t *out, const V &value) {
  if (value.kind != V::Kind::List || value.list.empty())
    fail("keys/sort must be a non-empty list of [field,direction] pairs");
  std::set<std::string> fields;
  for (const auto &pair : value.list) {
    if (pair.kind != V::Kind::List || pair.list.size() != 2)
      fail("invalid ordered field pair");
    const auto field = text(pair.list[0], "field");
    if (field.size() > 1024 * 1024 ||
        !bson_utf8_validate(field.data(), field.size(), false))
      fail("invalid ordered field UTF-8/length");
    const auto &direction = pair.list[1];
    if (!fields.insert(field).second)
      fail("duplicate ordered field");
    if (direction.kind != V::Kind::Number ||
        (direction.n != 1 && direction.n != -1))
      fail("direction must be 1 or -1");
    if (!bson_append_int32(out, field.c_str(), static_cast<int>(field.size()),
                           static_cast<int32_t>(direction.n)))
      fail("invalid ordered field");
    if (out->len > 8U * 1024U * 1024U)
      fail("ordered keys exceed request byte limit");
  }
}
int64_t count(const bson_t *reply, const char *name) {
  bson_iter_t it;
  if (!bson_iter_init_find(&it, reply, name))
    return 0;
  if (!BSON_ITER_HOLDS_NUMBER(&it))
    fail("invalid server result count");
  const auto n = bson_iter_as_int64(&it);
  if (n < 0 || n > INT64_C(9007199254740991))
    fail("server result count is not exactly representable");
  return n;
}
V field_value(const bson_t *reply, const char *name, bool canonical) {
  bson_iter_t it;
  if (!bson_iter_init_find(&it, reply, name))
    return V();
  Bson wrapper(bson_new());
  bson_append_value(wrapper.get(), "value", 5, bson_iter_value(&it));
  return from_bson(wrapper.get(), canonical).dict.at("value");
}
void log_discard(mongoc_log_level_t, const char *, const char *, void *) {}
bool transaction_topology(const bson_t *hello) {
  bson_iter_t field;
  const bool replica = bson_iter_init_find(&field, hello, "setName") && BSON_ITER_HOLDS_UTF8(&field);
  const bool router = bson_iter_init_find(&field, hello, "msg") && BSON_ITER_HOLDS_UTF8(&field) &&
                      std::string(bson_iter_utf8(&field, nullptr)) == "isdbgrid";
  const bool sessions = bson_iter_init_find(&field, hello, "logicalSessionTimeoutMinutes") && BSON_ITER_HOLDS_NUMBER(&field);
  const auto wire = bson_iter_init_find(&field, hello, "maxWireVersion") && BSON_ITER_HOLDS_NUMBER(&field)
                        ? bson_iter_as_int64(&field) : 0;
  return sessions && ((replica && wire >= 7) || (router && wire >= 8));
}
} // namespace
struct NativeMongodbDriver::Impl {
  struct Session {
    enum class Transaction { None, Active, Failed, Uncertain };
    mongoc_client_t *client = nullptr;
    mongoc_client_session_t *transaction = nullptr;
    Transaction state = Transaction::None;
    uintptr_t owner = 0;
    bool transaction_supported = false;
    std::string database;
    std::recursive_timed_mutex mutex;
    bool closed = false;
    void clear_transaction() {
      if (transaction)
        mongoc_client_session_destroy(transaction);
      transaction = nullptr;
      state = Transaction::None;
      owner = 0;
    }
    void close() {
      clear_transaction();
      if (client)
        mongoc_client_destroy(client);
      client = nullptr;
      closed = true;
    }
    ~Session() { close(); }
  };
  std::mutex mutex;
  std::map<std::string, std::shared_ptr<Session>> sessions;
  uint64_t next = 0;
};
NativeMongodbDriver::NativeMongodbDriver() : impl(std::make_unique<Impl>()) {
  mongoc_init();
  mongoc_log_set_handler(log_discard, nullptr);
}
NativeMongodbDriver::~NativeMongodbDriver() {
  impl.reset();
  mongoc_cleanup();
}
V NativeMongodbDriver::call(const std::string &method,
                            const std::vector<V> &args,
                            std::shared_ptr<const ExecutionControl> control,
                            uintptr_t owner) {
  check(control);
  if (method == "connect") {
    const auto c = config(args.at(0));
    auto uri_text = c.uri;
    if (!c.uri_env.empty()) {
      const char *env = std::getenv(c.uri_env.c_str());
      if (!env || !*env)
        fail("required connection environment variable is missing");
      uri_text = env;
    }
    bson_error_t e{};
    std::unique_ptr<mongoc_uri_t, decltype(&mongoc_uri_destroy)> uri(
        mongoc_uri_new_with_error(uri_text.c_str(), &e), &mongoc_uri_destroy);
    if (!uri)
      fail("invalid connection URI");
    const char *database = mongoc_uri_get_database(uri.get());
    if (database && *database && c.database != database)
      fail("URI database conflicts with database option");
    // No automatic SDK replay either. TLS policy cannot disable verification.
    if (mongoc_uri_get_option_as_bool(uri.get(), "tlsInsecure", false) ||
        mongoc_uri_get_option_as_bool(uri.get(), "tlsAllowInvalidCertificates",
                                      false) ||
        mongoc_uri_get_option_as_bool(uri.get(), "tlsAllowInvalidHostnames",
                                      false))
      fail("TLS verification cannot be disabled");
    if (!mongoc_write_concern_is_acknowledged(
            mongoc_uri_get_write_concern(uri.get())))
      fail("unacknowledged writes are unsupported");
    if (!mongoc_uri_set_option_as_bool(uri.get(), "retryWrites", false) ||
        !mongoc_uri_set_option_as_bool(uri.get(), "retryReads", false) ||
        !mongoc_uri_set_option_as_int32(
            uri.get(), "serverSelectionTimeoutMS",
            static_cast<int32_t>(
                std::max(1.0, std::ceil(c.connect_timeout * 1000)))) ||
        !mongoc_uri_set_option_as_int32(
            uri.get(), "connectTimeoutMS",
            static_cast<int32_t>(
                std::max(1.0, std::ceil(c.connect_timeout * 1000)))) ||
        !mongoc_uri_set_option_as_int32(
            uri.get(), "socketTimeoutMS",
            static_cast<int32_t>(
                std::max(1.0, std::ceil(c.socket_timeout * 1000)))))
      fail("cannot configure client budgets");
    auto session = std::make_shared<Impl::Session>();
    session->database = c.database;
    session->client = mongoc_client_new_from_uri(uri.get());
    if (!session->client)
      fail("cannot create client");
    mongoc_client_set_error_api(session->client, 2);
    Bson ping(bson_new()), reply(bson_new());
    BSON_APPEND_INT32(ping.get(), "ping", 1);
    if (!mongoc_client_command_simple(session->client, c.database.c_str(),
                                      ping.get(), nullptr, reply.get(), &e))
      error("connect", e);
    Bson hello(bson_new()), topology(bson_new());
    BSON_APPEND_INT32(hello.get(), "hello", 1);
    if (mongoc_client_command_simple(session->client, "admin", hello.get(), nullptr, topology.get(), &e))
      session->transaction_supported = transaction_topology(topology.get());
    check(control);
    std::lock_guard<std::mutex> lock(impl->mutex);
    const auto id = std::to_string(++impl->next);
    impl->sessions.emplace(id, session);
    return V::from(id);
  }
  if (args.empty() || args[0].kind != V::Kind::String)
    fail("invalid native connection");
  std::shared_ptr<Impl::Session> session;
  {
    std::lock_guard<std::mutex> lock(impl->mutex);
    auto it = impl->sessions.find(args[0].s);
    if (it == impl->sessions.end()) {
      if (method == "close" || method == "is_open")
        return V::from(false);
      fail("connection is closed");
    }
    session = it->second;
  }
  std::unique_lock<std::recursive_timed_mutex> lock(session->mutex,
                                                    std::defer_lock);
  while (!lock.try_lock_for(std::chrono::milliseconds(10)))
    check(control);
  check(control);
  if (method == "is_open")
    return V::from(!session->closed && session->state != Impl::Session::Transaction::Uncertain);
  if (method == "transaction_supported")
    return V::from(!session->closed && session->transaction_supported);
  if (method == "close") {
    if (session->state != Impl::Session::Transaction::None && session->owner != owner)
      fail("transaction is owned by another parallel branch");
    session->close();
    std::lock_guard<std::mutex> entries(impl->mutex);
    return V::from(impl->sessions.erase(args[0].s) != 0);
  }
  if (session->closed)
    fail("connection is closed");
  using State = Impl::Session::Transaction;
  if (session->state != State::None && session->owner != owner)
    fail("transaction is owned by another parallel branch");
  if (session->state == State::Uncertain)
    fail("transaction commit outcome is unknown; close and reconnect explicitly; do not replay");
  if (method == "begin") {
    if (session->state != State::None)
      fail("transaction already active; nested transactions are unsupported");
    Bson hello(bson_new()), reply(bson_new());
    BSON_APPEND_INT32(hello.get(), "hello", 1);
    bson_error_t e{};
    if (!mongoc_client_command_simple(session->client, "admin", hello.get(), nullptr, reply.get(), &e))
      error("transaction topology check", e);
    session->transaction_supported = transaction_topology(reply.get());
    if (!session->transaction_supported)
      fail("transactions require a replica set or supported sharded cluster, not a standalone service");
    std::unique_ptr<mongoc_session_opt_t, decltype(&mongoc_session_opts_destroy)> opts(
        mongoc_session_opts_new(), &mongoc_session_opts_destroy);
    mongoc_session_opts_set_causal_consistency(opts.get(), false);
    auto transaction = mongoc_client_start_session(session->client, opts.get(), &e);
    if (!transaction)
      error("start session", e);
    session->transaction = transaction;
    std::unique_ptr<mongoc_transaction_opt_t, decltype(&mongoc_transaction_opts_destroy)> txopts(
        mongoc_transaction_opts_new(), &mongoc_transaction_opts_destroy);
    std::unique_ptr<mongoc_read_concern_t, decltype(&mongoc_read_concern_destroy)> rc(
        mongoc_read_concern_new(), &mongoc_read_concern_destroy);
    std::unique_ptr<mongoc_write_concern_t, decltype(&mongoc_write_concern_destroy)> wc(
        mongoc_write_concern_new(), &mongoc_write_concern_destroy);
    std::unique_ptr<mongoc_read_prefs_t, decltype(&mongoc_read_prefs_destroy)> rp(
        mongoc_read_prefs_new(MONGOC_READ_PRIMARY), &mongoc_read_prefs_destroy);
    mongoc_read_concern_set_level(rc.get(), MONGOC_READ_CONCERN_LEVEL_SNAPSHOT);
    mongoc_write_concern_set_wmajority(wc.get(), 10000);
    mongoc_transaction_opts_set_read_concern(txopts.get(), rc.get());
    mongoc_transaction_opts_set_write_concern(txopts.get(), wc.get());
    mongoc_transaction_opts_set_read_prefs(txopts.get(), rp.get());
    mongoc_transaction_opts_set_max_commit_time_ms(txopts.get(), 30000);
    if (!mongoc_client_session_start_transaction(transaction, txopts.get(), &e)) {
      session->clear_transaction();
      error("begin", e);
    }
    session->state = State::Active;
    session->owner = owner;
    return V::from(true);
  }
  if (method == "commit" || method == "rollback") {
    if (session->state == State::None)
      fail("no active transaction");
    if (method == "commit" && session->state == State::Failed)
      fail("transaction is failed; rollback required");
    bson_error_t e{};
    if (method == "rollback") {
      const bool ok = mongoc_client_session_abort_transaction(session->transaction, &e);
      session->clear_transaction();
      if (!ok)
        error("rollback", e);
      return V::from(true);
    }
    Bson reply(bson_new());
    // Do not use with_transaction: Axon never replays application statements.
    // libmongoc's commit API may retry the commit command once per its specification.
    const bool ok = mongoc_client_session_commit_transaction(session->transaction, reply.get(), &e);
    session->state = State::Uncertain;
    if (!ok)
      fail("transaction commit outcome is unknown; close and reconnect explicitly; do not replay (domain " +
           std::to_string(e.domain) + ", code " + std::to_string(e.code) + ")");
    check(control);
    session->clear_transaction();
    return V::from(true);
  }
  if (session->state == State::Failed)
    fail("transaction is failed; rollback required");
  struct FailureGuard {
    Impl::Session &session;
    int exceptions = std::uncaught_exceptions();
    ~FailureGuard() {
      if (std::uncaught_exceptions() > exceptions && session.state == State::Active)
        session.state = State::Failed;
    }
  } failure_guard{*session};
  const bool find = method == "find" || method == "find_one",
             read_indexes = method == "list_indexes";
  const bool insert = method == "insert_one", update = method == "update_one",
             replace = method == "replace_one";
  const bool erase = method == "delete_one", aggregate = method == "aggregate";
  const bool index = method == "create_index",
             drop_index = method == "drop_index";
  const bool bulk = method == "bulk_write";
  if (session->transaction && (index || read_indexes || drop_index))
    fail("index operations are unsupported inside transactions; rollback required");
  if (!find && !read_indexes && !insert && !update && !replace && !erase &&
      !aggregate && !index && !drop_index && !bulk)
    fail("unsupported operation " + method);
  auto collection_name = text(args.at(1), "collection");
  if (collection_name.size() > 120 || collection_name.rfind("system.", 0) == 0)
    fail("invalid or reserved collection name");
  const auto raw_options = options(method, args);
  const auto bound = limits(raw_options);
  Bson opts(bson_new());
  bson_error_t session_error{};
  if (session->transaction && !mongoc_client_session_append(session->transaction, opts.get(), &session_error))
    error("append transaction session", session_error);
  if (find || read_indexes || aggregate || index || drop_index)
    BSON_APPEND_INT64(
        opts.get(), "maxTimeMS",
        static_cast<int64_t>(std::max(1.0, bound.timeout * 1000)));
  bool upsert = false, unique = false, ordered = true;
  std::string index_name;
  if (raw_options)
    for (const auto &item : raw_options->dict) {
      const auto &k = item.first;
      const auto &v = item.second;
      if (k == "timeout" || k == "max_rows" || k == "max_bytes" ||
          k == "encoding")
        continue;
      if (bulk && k == "ordered") {
        if (v.kind != V::Kind::Bool)
          fail("ordered must be bool");
        ordered = v.b;
      } else if (find && (k == "limit" || k == "skip" || k == "batch_size")) {
        auto n = positive(v, k, 1000000);
        if (std::floor(n) != n)
          fail(k + " must be an integer");
        BSON_APPEND_INT64(opts.get(),
                          k == "batch_size" ? "batchSize" : k.c_str(),
                          static_cast<int64_t>(n));
      } else if (find && k == "projection") {
        auto p = to_bson(v, false);
        BSON_APPEND_DOCUMENT(opts.get(), "projection", p.get());
      } else if (find && k == "sort") {
        Bson sort(bson_new());
        ordered_keys(sort.get(), v);
        BSON_APPEND_DOCUMENT(opts.get(), "sort", sort.get());
      } else if ((update || replace) && k == "upsert") {
        if (v.kind != V::Kind::Bool)
          fail("upsert must be bool");
        upsert = v.b;
      } else if (index && k == "unique") {
        if (v.kind != V::Kind::Bool)
          fail("unique must be bool");
        unique = v.b;
      } else if (index && k == "name")
        index_name = text(v, k);
      else
        fail("unknown operation option " + k);
    }
  if (upsert && !bound.canonical)
    fail("upsert requires canonical_ejson encoding");
  if (find && method == "find_one") {
    bson_iter_t i;
    if (bson_iter_init_find(&i, opts.get(), "limit"))
      fail("find_one does not accept limit");
    BSON_APPEND_INT64(opts.get(), "limit", 1);
  }
  Collection collection(mongoc_client_get_collection(
      session->client, session->database.c_str(), collection_name.c_str()));
  bson_error_t e{};
  if (bulk) {
    if (session->transaction && !ordered)
      fail("bulk_write inside a transaction requires ordered=true; rollback required");
    auto result = mongodb::execute_bulk(session->client, collection.get(), args.at(2), opts.get(), bound,
                                       ordered, session->transaction != nullptr, control);
    if (session->transaction && result.write_errors)
      session->state = State::Failed;
    return std::move(result.value);
  }
  std::unique_ptr<mongoc_read_prefs_t, decltype(&mongoc_read_prefs_destroy)> primary(
      session->transaction ? mongoc_read_prefs_new(MONGOC_READ_PRIMARY) : nullptr,
      &mongoc_read_prefs_destroy);
  if (find || read_indexes || aggregate) {
    Cursor cursor;
    if (find) {
      V empty = object();
      const auto &query = args.size() > 2 ? args[2] : empty;
      forbid_code(query, false);
      auto filter = to_bson(query, bound.canonical);
      cursor.reset(mongoc_collection_find_with_opts(
          collection.get(), filter.get(), opts.get(), primary.get()));
    } else if (aggregate) {
      if (args[2].kind != V::Kind::List)
        fail("pipeline must be a list");
      forbid_code(args[2], true);
      V pipeline = object();
      pipeline.dict["pipeline"] = args[2];
      for (const auto &stage : args[2].list)
        if (stage.kind != V::Kind::Dict || stage.dict.size() != 1)
          fail("each pipeline stage must have one operator");
      auto encoded = to_bson(pipeline, bound.canonical);
      cursor.reset(mongoc_collection_aggregate(collection.get(),
                                               MONGOC_QUERY_NONE, encoded.get(),
                                               opts.get(), primary.get()));
    } else
      cursor.reset(mongoc_collection_find_indexes_with_opts(collection.get(),
                                                            opts.get()));
    if (!cursor)
      fail("cannot create cursor");
    V rows = list();
    const bson_t *doc;
    size_t bytes = 2;
    while (true) {
      check(control);
      const bool next = mongoc_cursor_next(cursor.get(), &doc);
      check(control);
      if (!next)
        break;
      if (rows.list.size() >= bound.rows)
        fail("result row limit exceeded; use an explicit limit");
      V converted = from_bson(doc, bound.canonical);
      if (read_indexes) {
        bson_iter_t key;
        if (bson_iter_init_find(&key, doc, "key") &&
            BSON_ITER_HOLDS_DOCUMENT(&key)) {
          bson_iter_t fields;
          bson_iter_recurse(&key, &fields);
          V keys = list();
          while (bson_iter_next(&fields)) {
            if (!BSON_ITER_HOLDS_NUMBER(&fields) &&
                !BSON_ITER_HOLDS_UTF8(&fields))
              fail("unsupported index key type");
            V pair = list();
            pair.list = {
                V::from(std::string(bson_iter_key(&fields))),
                BSON_ITER_HOLDS_UTF8(&fields)
                    ? V::from(std::string(bson_iter_utf8(&fields, nullptr)))
                    : V::from(bson_iter_as_double(&fields))};
            keys.list.push_back(std::move(pair));
          }
          converted.dict.erase("key");
          converted.dict["keys"] = std::move(keys);
        }
      }
      bytes += json_stringify(data_wire::encode(converted), 0).size() + 1;
      if (bytes > bound.bytes)
        fail("result byte limit exceeded");
      rows.list.push_back(std::move(converted));
    }
    if (mongoc_cursor_error(cursor.get(), &e))
      error(method, e);
    if (method == "find_one")
      return rows.list.empty() ? V() : rows.list.front();
    return rows;
  }
  Bson reply(bson_new());
  V result = object();
  result.dict["acknowledged"] = V::from(true);
  bool ok = false;
  if (insert) {
    if (args[2].kind != V::Kind::Dict)
      fail("insert document must be a dictionary");
    if (!bound.canonical && !args[2].dict.count("_id"))
      fail("native insert requires an explicit _id; use canonical_ejson for "
           "generated ObjectIds");
    auto document = to_bson(args[2], bound.canonical);
    bson_iter_t id;
    if (!bson_iter_init_find(&id, document.get(), "_id")) {
      bson_oid_t oid;
      bson_oid_init(&oid, nullptr);
      BSON_APPEND_OID(document.get(), "_id", &oid);
    }
    if (document->len > 8U * 1024U * 1024U)
      fail("document exceeds request byte limit");
    result.dict["inserted_id"] =
        field_value(document.get(), "_id", bound.canonical);
    ok = mongoc_collection_insert_one(collection.get(), document.get(),
                                      opts.get(), reply.get(), &e);
  } else if (update || replace || erase) {
    forbid_code(args[2], false);
    auto filter = to_bson(args[2], bound.canonical);
    if (erase)
      ok = mongoc_collection_delete_one(collection.get(), filter.get(),
                                        opts.get(), reply.get(), &e);
    else {
      if (replace &&
          (args[3].kind != V::Kind::Dict || !args[3].dict.count("_id")))
        fail("replacement requires an explicit _id");
      forbid_code(args[3], false);
      auto document = to_bson(args[3], bound.canonical);
      BSON_APPEND_BOOL(opts.get(), "upsert", upsert);
      if (update)
        ok = mongoc_collection_update_one(collection.get(), filter.get(),
                                          document.get(), opts.get(),
                                          reply.get(), &e);
      else
        ok = mongoc_collection_replace_one(collection.get(), filter.get(),
                                           document.get(), opts.get(),
                                           reply.get(), &e);
    }
    if (ok) {
      if (erase)
        result.dict["deleted_count"] =
            V::from(static_cast<double>(count(reply.get(), "deletedCount")));
      else {
        result.dict["matched_count"] =
            V::from(static_cast<double>(count(reply.get(), "matchedCount")));
        result.dict["modified_count"] =
            V::from(static_cast<double>(count(reply.get(), "modifiedCount")));
        result.dict["upserted_id"] =
            field_value(reply.get(), "upsertedId", bound.canonical);
      }
    }
  } else {
    Bson command(bson_new());
    if (index) {
      if (index_name.empty())
        fail("create_index requires an explicit name option");
      Bson keys(bson_new());
      ordered_keys(keys.get(), args[2]);
      BSON_APPEND_UTF8(command.get(), "createIndexes", collection_name.c_str());
      Bson indexes(bson_new()), spec(bson_new());
      BSON_APPEND_DOCUMENT(spec.get(), "key", keys.get());
      BSON_APPEND_UTF8(spec.get(), "name", index_name.c_str());
      BSON_APPEND_BOOL(spec.get(), "unique", unique);
      BSON_APPEND_DOCUMENT(indexes.get(), "0", spec.get());
      BSON_APPEND_ARRAY(command.get(), "indexes", indexes.get());
    } else {
      index_name = text(args[2], "index name");
      if (index_name == "*")
        fail("wildcard index removal is unsupported");
      BSON_APPEND_UTF8(command.get(), "dropIndexes", collection_name.c_str());
      BSON_APPEND_UTF8(command.get(), "index", index_name.c_str());
    }
    ok = mongoc_client_command_with_opts(
        session->client, session->database.c_str(), command.get(), nullptr,
        opts.get(), reply.get(), &e);
    result.dict["name"] = V::from(index_name);
  }
  if (!ok)
    error(method, e);
  check(control);
  return result;
}
void NativeMongodbDriver::release_owner(uintptr_t owner) noexcept {
  try {
    std::vector<std::shared_ptr<Impl::Session>> sessions;
    {
      std::lock_guard<std::mutex> lock(impl->mutex);
      for (const auto &entry : impl->sessions)
        sessions.push_back(entry.second);
    }
    for (auto &session : sessions) {
      std::lock_guard<std::recursive_timed_mutex> lock(session->mutex);
      if (session->state == Impl::Session::Transaction::None || session->owner != owner)
        continue;
      if (session->state == Impl::Session::Transaction::Uncertain)
        session->close();
      else {
        bson_error_t e{};
        if (mongoc_client_session_abort_transaction(session->transaction, &e))
          session->clear_transaction();
        else
          session->close();
      }
    }
  } catch (...) {
  }
}
} // namespace axon
