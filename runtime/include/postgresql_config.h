#pragma once
#include "interfaces.hpp"
#include <cmath>
#include <map>
#include <regex>
#include <stdexcept>
namespace axon::postgresql {
using V = AxonValue;
[[noreturn]] inline void fail(const std::string &message) {
  throw std::runtime_error("SqlError: postgresql: " + message);
}
inline std::string text(const V &value, const std::string &field,
                        bool empty = false) {
  if (value.kind != V::Kind::String ||
      value.s.find('\0') != std::string::npos || (!empty && value.s.empty()))
    fail(field + " must be a non-empty NUL-free string");
  return value.s;
}
inline double positive(const V &value, const std::string &field,
                       double maximum) {
  if (value.kind != V::Kind::Number || !std::isfinite(value.n) ||
      value.n <= 0 || value.n > maximum)
    fail("invalid " + field);
  return value.n;
}
inline std::string environment_name(const V &value, const std::string &field) {
  auto name = text(value, field);
  static const std::regex pattern("^[A-Za-z_][A-Za-z0-9_]*$");
  if (!std::regex_match(name, pattern))
    fail(field + " must name an environment variable");
  return name;
}
struct Config {
  std::map<std::string, std::string> parameters;
  std::string executable = "axon-db-postgresql", connection_string,
              connection_env, password_env;
  double connect_timeout = 10;
  bool readonly = false;
};
inline Config config(const V &value, bool explicit_fields = false) {
  if (value.kind != V::Kind::Dict)
    fail("configuration must be a dictionary");
  if (explicit_fields &&
      (!value.dict.count("driver") || !value.dict.count("database")))
    fail("flow configuration requires explicit driver and database fields");
  Config out;
  for (const auto &e : value.dict) {
    const auto &k = e.first;
    const auto &v = e.second;
    if (k == "driver") {
      if (text(v, k) != "postgresql")
        fail("incorrect driver");
    } else if (k == "database")
      out.parameters["dbname"] = text(v, k);
    else if (k == "name")
      (void)text(v, k, true);
    else if (k == "executable")
      out.executable = text(v, k);
    else if (k == "connection_string")
      out.connection_string = text(v, k);
    else if (k == "connection_string_env")
      out.connection_env = environment_name(v, k);
    else if (k == "password_env")
      out.password_env = environment_name(v, k);
    else if (k == "password")
      out.parameters[k] = text(v, k, true);
    else if (k == "host" || k == "hostaddr" || k == "user" ||
             k == "sslrootcert" || k == "sslcert" || k == "sslkey" ||
             k == "application_name" || k == "passfile")
      out.parameters[k] = text(v, k);
    else if (k == "port") {
      auto n = positive(v, k, 65535);
      if (std::floor(n) != n)
        fail("port must be an integer");
      out.parameters[k] = std::to_string(static_cast<unsigned>(n));
    } else if (k == "connect_timeout")
      out.connect_timeout = positive(v, k, 300);
    else if (k == "readonly") {
      if (v.kind != V::Kind::Bool)
        fail("readonly must be bool");
      out.readonly = v.b;
    } else if (k == "sslmode") {
      const auto mode = text(v, k);
      if (mode != "disable" && mode != "allow" && mode != "prefer" &&
          mode != "require" && mode != "verify-ca" && mode != "verify-full")
        fail("invalid sslmode");
      out.parameters[k] = mode;
    } else
      fail("unknown connection option " + k);
  }
  if (!out.connection_string.empty() && !out.connection_env.empty())
    fail("connection_string and connection_string_env are mutually exclusive");
  if (!out.password_env.empty() && out.parameters.count("password"))
    fail("password and password_env are mutually exclusive");
  if (out.connection_string.empty() && out.connection_env.empty()) {
    if (!out.parameters.count("dbname"))
      out.parameters["dbname"] = "postgres";
    if (!out.parameters.count("host"))
      out.parameters["host"] = "127.0.0.1";
    if (!out.parameters.count("port"))
      out.parameters["port"] = "5432";
  }
  if (!out.parameters.count("application_name") &&
      out.connection_string.empty() && out.connection_env.empty())
    out.parameters["application_name"] = "axon";
  return out;
}
struct Limits {
  double timeout = 30;
  size_t rows = 10000, bytes = 8 * 1024 * 1024;
};
inline Limits limits(const V *options) {
  Limits out;
  if (!options)
    return out;
  if (options->kind != V::Kind::Dict)
    fail("query options must be a dictionary");
  for (const auto &e : options->dict) {
    if (e.first == "timeout")
      out.timeout = positive(e.second, e.first, 3600);
    else if (e.first == "max_rows" || e.first == "max_bytes") {
      const auto n =
          positive(e.second, e.first,
                   e.first == "max_rows" ? 1000000 : 64 * 1024 * 1024);
      if (std::floor(n) != n)
        fail(e.first + " must be an integer");
      if (e.first == "max_rows")
        out.rows = static_cast<size_t>(n);
      else
        out.bytes = static_cast<size_t>(n);
    } else
      fail("unknown query option " + e.first);
  }
  return out;
}
} // namespace axon::postgresql
