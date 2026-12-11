#include "native_driver.h"
#include "parameter_scan.h"
#include "postgresql_config.h"
#include <climits>
#include <cstdlib>
#include <iomanip>
#include <libpq-fe.h>
#include <locale>
#include <mutex>
#include <set>
#include <sstream>
#ifdef _WIN32
#include <winsock2.h>
#else
#include <cerrno>
#include <poll.h>
#endif
namespace axon {
namespace {
using namespace postgresql;
using Value = AxonValue;
Value object() {
  Value out;
  out.kind = Value::Kind::Dict;
  return out;
}
Value array() {
  Value out;
  out.kind = Value::Kind::List;
  return out;
}
Value string(const std::string &value) { return Value::from(value); }
struct Result {
  PGresult *value = nullptr;
  ~Result() {
    if (value)
      PQclear(value);
  }
};
struct Connection {
  PGconn *value = nullptr;
  std::timed_mutex mutex;
  uintptr_t owner = 0;
  std::vector<std::string> notices;
  size_t notice_bytes = 0;
  ~Connection() {
    if (value)
      PQfinish(value);
  }
  void close() {
    if (value)
      PQfinish(value);
    value = nullptr;
    owner = 0;
  }
};
void notice(void *raw, const char *message) {
  // libpq must not write unbounded server notices to the adapter's stderr.
  auto *conn = static_cast<Connection *>(raw);
  try {
    std::string data = message ? message : "";
    if (conn->notices.size() < 32 && conn->notice_bytes + data.size() <= 8192) {
      conn->notice_bytes += data.size();
      conn->notices.push_back(std::move(data));
    }
  } catch (...) {
  }
}
bool wait_socket(int fd, bool writing, int milliseconds = 10) {
  if (fd < 0)
    fail("connection has no socket");
#ifdef _WIN32
  WSAPOLLFD descriptor{};
  descriptor.fd = static_cast<SOCKET>(fd);
  descriptor.events = writing ? POLLWRNORM : POLLRDNORM;
  const int status = WSAPoll(&descriptor, 1, milliseconds);
  if (status == SOCKET_ERROR && WSAGetLastError() != WSAEINTR)
    fail("socket wait failed");
#else
  pollfd descriptor{};
  descriptor.fd = fd;
  descriptor.events = writing ? POLLOUT : POLLIN;
  const int status = poll(&descriptor, 1, milliseconds);
  if (status < 0 && errno != EINTR)
    fail("socket wait failed");
#endif
  return status > 0;
}
std::string required_env(const std::string &key) {
  const char *value = std::getenv(key.c_str());
  if (!value || !*value)
    fail("required environment variable is missing: " + key);
  return value;
}
void connect(Connection &conn, Config cfg, const ExecutionControl &control) {
  auto values = cfg.parameters;
  std::string uri = cfg.connection_env.empty()
                        ? cfg.connection_string
                        : required_env(cfg.connection_env);
  if (!uri.empty()) {
    char *error = nullptr;
    auto *parsed = PQconninfoParse(uri.c_str(), &error);
    if (!parsed) {
      if (error)
        PQfreemem(error);
      fail("invalid connection string");
    }
    for (auto *option = parsed; option->keyword; ++option) {
      const std::string key = option->keyword;
      if ((key == "sslmode" || key == "application_name") && option->val &&
          *option->val && !values.count(key))
        values[key] = option->val;
    }
    PQconninfoFree(parsed);
  }
  if (!values.count("sslmode"))
    values["sslmode"] = "verify-full";
  if (!values.count("application_name"))
    values["application_name"] = "axon";
  values["client_encoding"] = "UTF8";
  if (!cfg.password_env.empty())
    values["password"] = required_env(cfg.password_env);
  std::vector<std::string> keys, items;
  if (!uri.empty()) {
    keys.push_back("dbname");
    items.push_back(uri);
  }
  for (const auto &item : values) {
    keys.push_back(item.first);
    items.push_back(item.second);
  }
  std::vector<const char *> key_ptrs, value_ptrs;
  for (size_t i = 0; i < keys.size(); ++i) {
    key_ptrs.push_back(keys[i].c_str());
    value_ptrs.push_back(items[i].c_str());
  }
  key_ptrs.push_back(nullptr);
  value_ptrs.push_back(nullptr);
  conn.value = PQconnectStartParams(key_ptrs.data(), value_ptrs.data(), 1);
  if (!conn.value)
    fail("cannot allocate connection");
  for (;;) {
    control.check();
    auto status = PQconnectPoll(conn.value);
    if (status == PGRES_POLLING_OK)
      break;
    if (status == PGRES_POLLING_FAILED)
      fail(PQerrorMessage(conn.value));
    if (status == PGRES_POLLING_READING || status == PGRES_POLLING_WRITING)
      wait_socket(PQsocket(conn.value), status == PGRES_POLLING_WRITING);
  }
  if (PQsetnonblocking(conn.value, 1) != 0)
    fail("cannot set nonblocking mode");
  PQsetNoticeProcessor(conn.value, &notice, &conn);
}
void flush(PGconn *conn, const ExecutionControl &control) {
  for (;;) {
    control.check();
    const int state = PQflush(conn);
    if (state == 0)
      return;
    if (state < 0)
      fail(PQerrorMessage(conn));
    wait_socket(PQsocket(conn), true);
  }
}
void consume(PGconn *conn, const ExecutionControl &control) {
  while (PQisBusy(conn)) {
    control.check();
    if (!PQconsumeInput(conn))
      fail(PQerrorMessage(conn));
    if (PQisBusy(conn))
      wait_socket(PQsocket(conn), false);
  }
}
void sync_owner(Connection &conn, uintptr_t owner) {
  if (!conn.value) {
    conn.owner = 0;
    return;
  }
  const auto state = PQtransactionStatus(conn.value);
  conn.owner =
      (state == PQTRANS_INTRANS || state == PQTRANS_INERROR) ? owner : 0;
}
void cancel_and_drain(Connection &conn, bool cancel) noexcept {
  if (!conn.value)
    return;
  try {
    const auto cleanup = ExecutionControl().child(1, "PostgreSQL cleanup");
    if (cancel) {
      auto *request = PQcancelCreate(conn.value);
      if (!request)
        throw std::runtime_error("cannot allocate cancellation");
      try {
        if (!PQcancelStart(request))
          throw std::runtime_error("cannot send cancellation");
        for (;;) {
          cleanup.check();
          auto state = PQcancelPoll(request);
          if (state == PGRES_POLLING_OK)
            break;
          if (state == PGRES_POLLING_FAILED)
            throw std::runtime_error("cancellation failed");
          if (state == PGRES_POLLING_READING || state == PGRES_POLLING_WRITING)
            wait_socket(PQcancelSocket(request),
                        state == PGRES_POLLING_WRITING);
        }
      } catch (...) {
        PQcancelFinish(request);
        throw;
      }
      PQcancelFinish(request);
    }
    flush(conn.value, cleanup);
    for (;;) {
      consume(conn.value, cleanup);
      Result result;
      result.value = PQgetResult(conn.value);
      if (!result.value)
        break;
      auto state = PQresultStatus(result.value);
      if (state == PGRES_COPY_IN || state == PGRES_COPY_OUT ||
          state == PGRES_COPY_BOTH)
        throw std::runtime_error("COPY connection cannot be drained");
    }
    if (PQstatus(conn.value) != CONNECTION_OK)
      conn.close();
  } catch (...) {
    conn.close();
  }
}
struct Parameters {
  std::vector<std::string> storage;
  std::vector<Oid> types;
  std::vector<const char *> values;
  std::vector<int> lengths, formats;
  explicit Parameters(const Value &params) {
    if (params.kind == Value::Kind::Dict && params.dict.empty())
      return;
    if (params.kind != Value::Kind::List)
      fail("PostgreSQL parameters require a list and positional $1, $2 "
           "placeholders");
    if (params.list.size() > 10000)
      fail("parameter count limit exceeded");
    storage.resize(params.list.size());
    types.resize(params.list.size());
    values.resize(params.list.size());
    lengths.resize(params.list.size());
    formats.resize(params.list.size());
    static const char empty = 0;
    for (size_t i = 0; i < params.list.size(); ++i) {
      const auto &value = params.list[i];
      if (value.kind == Value::Kind::Null) {
        values[i] = nullptr;
        continue;
      }
      if (value.kind == Value::Kind::Bool) {
        types[i] = 16;
        storage[i] = value.b ? "true" : "false";
      } else if (value.kind == Value::Kind::Number) {
        if (!std::isfinite(value.n))
          fail("non-finite bound number");
        types[i] = 701;
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::setprecision(17) << value.n;
        storage[i] = out.str();
      } else if (value.kind == Value::Kind::String)
        storage[i] = text(value, "bound text", true);
      else if (value.kind == Value::Kind::Bytes) {
        if (value.bytes.size() > INT_MAX)
          fail("bound bytes too large");
        types[i] = 17;
        formats[i] = 1;
        values[i] = value.bytes.empty()
                        ? &empty
                        : reinterpret_cast<const char *>(value.bytes.data());
        lengths[i] = static_cast<int>(value.bytes.size());
        continue;
      } else
        fail("bound parameters must be scalar values or bytes");
      values[i] = storage[i].c_str();
    }
  }
};
Value integer(const std::string &raw) {
  try {
    size_t used = 0;
    const auto n = std::stoll(raw, &used);
    if (used != raw.size())
      fail("invalid integer result");
    if (n >= -9007199254740991LL && n <= 9007199254740991LL)
      return Value::from(static_cast<double>(n));
  } catch (const std::out_of_range &) {
  } catch (const std::invalid_argument &) {
    fail("invalid integer result");
  }
  return string(raw);
}
Value cell(PGresult *result, int row, int column) {
  if (PQgetisnull(result, row, column))
    return Value();
  const auto *data = PQgetvalue(result, row, column);
  const int length = PQgetlength(result, row, column);
  const std::string raw(data, static_cast<size_t>(length));
  const auto type = PQftype(result, column);
  if (type == 16) {
    if (raw != "t" && raw != "f")
      fail("invalid boolean result");
    return Value::from(raw == "t");
  }
  if (type == 20 || type == 21 || type == 23 || type == 26)
    return integer(raw);
  if (type == 700 || type == 701) {
    std::istringstream in(raw);
    in.imbue(std::locale::classic());
    double number = 0;
    in >> number;
    if (!in || !in.eof() || !std::isfinite(number))
      fail("non-finite or invalid floating result");
    return Value::from(number);
  }
  if (type == 17) {
    size_t size = 0;
    auto *bytes =
        PQunescapeBytea(reinterpret_cast<const unsigned char *>(data), &size);
    if (!bytes)
      fail("invalid bytea result");
    Value out;
    out.kind = Value::Kind::Bytes;
    try {
      out.bytes.assign(bytes, bytes + size);
    } catch (...) {
      PQfreemem(bytes);
      throw;
    }
    PQfreemem(bytes);
    return out;
  }
  return string(raw); // NUMERIC remains exact text; JSON, UUID, dates and
                      // arrays are explicit strings.
}
Value columns(PGresult *result) {
  Value out = array();
  std::set<std::string> used;
  for (int i = 0; i < PQnfields(result); ++i) {
    std::string name = PQfname(result, i);
    if (!used.insert(name).second)
      fail("duplicate result column; use SQL aliases");
    out.list.push_back(string(name));
  }
  return out;
}
Value metadata(Connection &conn, PGresult *result, Value names, Value rows) {
  Value out = object();
  out.dict["columns"] = std::move(names);
  out.dict["rows"] = std::move(rows);
  const std::string command = PQcmdStatus(result);
  const std::string verb = command.substr(0, command.find(' '));
  const std::string changes = PQcmdTuples(result);
  const bool dml = verb == "INSERT" || verb == "UPDATE" || verb == "DELETE" ||
                   verb == "MERGE";
  out.dict["changes"] =
      dml && !changes.empty() ? integer(changes) : Value::from(0.0);
  out.dict["last_insert_id"] = Value();
  out.dict["command"] = string(PQcmdStatus(result));
  auto state = PQtransactionStatus(conn.value);
  out.dict["in_transaction"] =
      Value::from(state == PQTRANS_INTRANS || state == PQTRANS_INERROR);
  Value notices = array();
  for (const auto &n : conn.notices)
    notices.list.push_back(string(n));
  out.dict["notices"] = std::move(notices);
  return out;
}
Value run(Connection &conn, const std::string &code, const Value &params,
          bool script, const ExecutionControl &control, const Limits &limits,
          uintptr_t owner) {
  if (code.empty() || code.size() > 1024 * 1024 ||
      code.find('\0') != std::string::npos)
    fail("SQL statement requires 1 through 1048576 NUL-free bytes");
  Parameters bound(params);
  if (!script && !bound.values.empty()) {
    const char *standard =
        PQparameterStatus(conn.value, "standard_conforming_strings");
    validate_parameters(code, bound.values.size(),
                        standard && std::string(standard) == "off");
  }
  conn.notices.clear();
  conn.notice_bytes = 0;
  const int sent =
      script ? PQsendQuery(conn.value, code.c_str())
             : PQsendQueryParams(conn.value, code.c_str(),
                                 static_cast<int>(bound.values.size()),
                                 bound.types.data(), bound.values.data(),
                                 bound.lengths.data(), bound.formats.data(), 0);
  if (!sent)
    fail(PQerrorMessage(conn.value));
  Value results = array(), names = array(), rows = array();
  size_t bytes = 0, row_count = 0;
  bool need_cancel = true;
  try {
    if (!PQsetSingleRowMode(conn.value))
      fail("cannot enable row streaming");
    flush(conn.value, control);
    for (;;) {
      consume(conn.value, control);
      control.check();
      Result result;
      result.value = PQgetResult(conn.value);
      if (!result.value)
        break;
      const auto state = PQresultStatus(result.value);
      if (state == PGRES_EMPTY_QUERY) {
        need_cancel = false;
        fail("SQL contains no statement");
      }
      if (state == PGRES_COPY_IN || state == PGRES_COPY_OUT ||
          state == PGRES_COPY_BOTH) {
        conn.close();
        fail("COPY streaming is unsupported; connection closed");
      }
      if (state != PGRES_SINGLE_TUPLE && state != PGRES_TUPLES_OK &&
          state != PGRES_COMMAND_OK && state != PGRES_EMPTY_QUERY) {
        const char *code_ = PQresultErrorField(result.value, PG_DIAG_SQLSTATE);
        std::string message = code_ ? std::string(code_) + ": " : "";
        message += PQresultErrorMessage(result.value);
        need_cancel = false;
        fail(message);
      }
      if (names.list.empty())
        names = columns(result.value);
      for (int r = 0; r < PQntuples(result.value); ++r) {
        if (++row_count > limits.rows)
          fail("row limit exceeded");
        Value row = object();
        for (int c = 0; c < PQnfields(result.value); ++c) {
          const auto &key = names.list[static_cast<size_t>(c)].s;
          bytes +=
              key.size() + static_cast<size_t>(PQgetlength(result.value, r, c));
          if (bytes > limits.bytes)
            fail("byte limit exceeded");
          row.dict[key] = cell(result.value, r, c);
        }
        rows.list.push_back(std::move(row));
      }
      if (state != PGRES_SINGLE_TUPLE) {
        results.list.push_back(
            metadata(conn, result.value, std::move(names), std::move(rows)));
        names = array();
        rows = array();
      }
    }
    sync_owner(conn, owner);
    // Transaction status is reliable only after the full request was drained.
    for (auto &item : results.list) {
      const auto state = PQtransactionStatus(conn.value);
      item.dict["in_transaction"] =
          Value::from(state == PQTRANS_INTRANS || state == PQTRANS_INERROR);
    }
    if (script)
      return results;
    if (results.list.size() != 1)
      fail("query/execute requires one statement");
    return std::move(results.list[0]);
  } catch (...) {
    cancel_and_drain(conn, need_cancel);
    sync_owner(conn, owner);
    throw;
  }
}
} // namespace
struct NativePostgresqlDriver::Impl {
  std::mutex mutex;
  std::map<std::string, std::shared_ptr<Connection>> connections;
  uint64_t next = 0;
};
NativePostgresqlDriver::NativePostgresqlDriver()
    : impl(std::make_unique<Impl>()) {}
NativePostgresqlDriver::~NativePostgresqlDriver() = default;
void NativePostgresqlDriver::validate_config(const Value &value,
                                             bool explicit_fields) {
  (void)postgresql::config(value, explicit_fields);
}
Value NativePostgresqlDriver::call(
    const std::string &name, const std::vector<Value> &args,
    std::shared_ptr<const ExecutionControl> inherited, uintptr_t owner) {
  const auto parent = inherited ? *inherited : ExecutionControl();
  parent.check();
  if (name == "connect") {
    if (args.size() != 1)
      fail("connect requires one configuration dictionary");
    const auto cfg = config(args[0]);
    const auto control =
        parent.child(cfg.connect_timeout, "PostgreSQL connect");
    auto conn = std::make_shared<Connection>();
    connect(*conn, cfg, control);
    if (cfg.readonly)
      (void)run(*conn, "SET default_transaction_read_only=on", array(), false,
                control, Limits(), owner);
    std::lock_guard<std::mutex> lock(impl->mutex);
    const auto token = std::to_string(++impl->next);
    impl->connections[token] = conn;
    return string(token);
  }
  std::shared_ptr<Connection> conn;
  {
    std::lock_guard<std::mutex> lock(impl->mutex);
    auto it = impl->connections.find(args.at(0).s);
    if (it == impl->connections.end()) {
      if (name == "is_open" || name == "close")
        return Value::from(false);
      fail("connection is closed");
    }
    conn = it->second;
  }
  const bool query = name == "query" || name == "execute",
             script = name == "script",
             tx = name == "begin" || name == "commit" || name == "rollback";
  const auto bound = limits(query && args.size() == 4    ? &args[3]
                            : script && args.size() == 3 ? &args[2]
                                                         : nullptr);
  const auto control = parent.child(bound.timeout, "PostgreSQL request");
  std::unique_lock<std::timed_mutex> lock(conn->mutex, std::defer_lock);
  while (!lock.try_lock_for(std::chrono::milliseconds(10)))
    control.check();
  control.check();
  if (name == "is_open")
    return Value::from(conn->value && PQstatus(conn->value) == CONNECTION_OK);
  if (name == "close") {
    if (conn->owner && conn->owner != owner)
      fail("transaction is owned by another parallel branch");
    conn->close();
    std::lock_guard<std::mutex> registry(impl->mutex);
    impl->connections.erase(args[0].s);
    return Value::from(true);
  }
  if (!conn->value || PQstatus(conn->value) != CONNECTION_OK) {
    conn->close();
    fail("connection is closed; reconnect explicitly");
  }
  if (conn->owner && conn->owner != owner)
    fail("transaction is owned by another parallel branch");
  if (!query && !script && !tx)
    fail("unknown function " + name);
  if (tx) {
    const auto state = PQtransactionStatus(conn->value);
    if (name == "begin" && state != PQTRANS_IDLE)
      fail("transaction already active");
    if (name != "begin" && state == PQTRANS_IDLE)
      fail("no active transaction");
    if (name == "commit" && state == PQTRANS_INERROR)
      fail("transaction is failed; rollback required");
  }
  const auto sql = tx ? (name == "begin"    ? "BEGIN"
                         : name == "commit" ? "COMMIT"
                                            : "ROLLBACK")
                      : text(args[1], "SQL statement");
  auto result = run(*conn, sql, query && args.size() >= 3 ? args[2] : array(),
                    script, control, bound, owner);
  if (tx)
    return Value::from(true);
  return name == "query" ? std::move(result.dict.at("rows")) : result;
}
void NativePostgresqlDriver::release_owner(uintptr_t owner) noexcept {
  try {
    std::vector<std::shared_ptr<Connection>> all;
    {
      std::lock_guard<std::mutex> lock(impl->mutex);
      for (const auto &c : impl->connections)
        all.push_back(c.second);
    }
    for (auto &conn : all) {
      std::lock_guard<std::timed_mutex> lock(conn->mutex);
      if (conn->value && conn->owner == owner) {
        try {
          (void)run(*conn, "ROLLBACK", array(), false,
                    ExecutionControl().child(1, "PostgreSQL owner cleanup"),
                    Limits(), owner);
        } catch (...) {
          conn->close();
        }
      }
    }
  } catch (...) {
  }
}
} // namespace axon
