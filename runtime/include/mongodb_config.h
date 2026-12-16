#pragma once
#include "interfaces.hpp"
#include <cmath>
#include <cstddef>
#include <regex>
#include <stdexcept>
namespace axon::mongodb {
using V = AxonValue;
inline constexpr std::size_t max_bulk_operations = 1000;
[[noreturn]] inline void fail(const std::string &message) {
  throw std::runtime_error("DataError: mongodb: " + message);
}
inline std::string text(const V &v, const std::string &name,
                        bool empty = false) {
  if (v.kind != V::Kind::String || v.s.find('\0') != std::string::npos ||
      (!empty && v.s.empty()))
    fail(name + " must be a non-empty NUL-free string");
  return v.s;
}
inline double positive(const V &v, const std::string &name, double maximum) {
  if (v.kind != V::Kind::Number || !std::isfinite(v.n) || v.n <= 0 ||
      v.n > maximum)
    fail("invalid " + name);
  return v.n;
}
struct Config {
  std::string database, uri, uri_env, executable = "axon-db-mongodb";
  double connect_timeout = 10, socket_timeout = 30;
};
inline Config config(const V &value, bool = false) {
  if (value.kind != V::Kind::Dict)
    fail("configuration must be a dictionary");
  Config c;
  for (const auto &item : value.dict) {
    const auto &k = item.first;
    const auto &v = item.second;
    if (k == "driver") {
      if (text(v, k) != "mongodb")
        fail("incorrect driver");
    } else if (k == "database")
      c.database = text(v, k);
    else if (k == "connection_string") {
      c.uri = text(v, k);
      if (c.uri.rfind("mongodb://", 0) != 0 &&
          c.uri.rfind("mongodb+srv://", 0) != 0)
        fail("connection_string must use mongodb:// or mongodb+srv://");
    } else if (k == "connection_string_env") {
      c.uri_env = text(v, k);
      if (!std::regex_match(c.uri_env, std::regex("^[A-Za-z_][A-Za-z0-9_]*$")))
        fail("connection_string_env must name an environment variable");
    } else if (k == "executable")
      c.executable = text(v, k);
    else if (k == "name")
      (void)text(v, k, true);
    else if (k == "connect_timeout")
      c.connect_timeout = positive(v, k, 300);
    else if (k == "socket_timeout")
      c.socket_timeout = positive(v, k, 300);
    else
      fail("unknown connection option " + k);
  }
  if (c.database.empty())
    fail("database is required");
  if (c.database.size() > 63 ||
      c.database.find_first_of("/\\. \"$*<>:|?") != std::string::npos)
    fail("invalid database name");
  if (c.uri.empty() == c.uri_env.empty())
    fail("provide exactly one of connection_string or connection_string_env");
  return c;
}
struct Options {
  double timeout = 30;
  size_t rows = 10000, bytes = 8U * 1024U * 1024U;
  bool canonical = false;
};
inline Options limits(const V *value) {
  Options o;
  if (!value)
    return o;
  if (value->kind != V::Kind::Dict)
    fail("options must be a dictionary");
  for (const auto &item : value->dict) {
    if (item.first == "timeout")
      o.timeout = positive(item.second, item.first, 3600);
    else if (item.first == "max_rows" || item.first == "max_bytes") {
      auto n =
          positive(item.second, item.first,
                   item.first == "max_rows" ? 1000000 : 64U * 1024U * 1024U);
      if (std::floor(n) != n)
        fail(item.first + " must be an integer");
      if (item.first == "max_rows")
        o.rows = static_cast<size_t>(n);
      else
        o.bytes = static_cast<size_t>(n);
    } else if (item.first == "encoding") {
      auto encoding = text(item.second, item.first);
      if (encoding != "native" && encoding != "canonical_ejson")
        fail("unsupported encoding");
      o.canonical = encoding == "canonical_ejson";
    }
  }
  return o;
}
inline const V *options(const std::string &method, const std::vector<V> &args) {
  size_t index = method == "update_one" || method == "replace_one" ? 4
                 : method == "list_indexes"                        ? 2
                                                                   : 3;
  return args.size() > index ? &args[index] : nullptr;
}
} // namespace axon::mongodb
