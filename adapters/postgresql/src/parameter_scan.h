#pragma once
#include "postgresql_config.h"
#include <set>
namespace axon::postgresql {
// Count native $n bindings without rewriting SQL or inspecting quoted/comment
// text. PostgreSQL still parses and validates the actual statement on the
// server.
inline std::set<unsigned> parameter_slots(const std::string &sql,
                                          bool legacy_strings) {
  auto ident = [](unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '$' || c >= 128;
  };
  auto first = [](unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           c >= 128;
  };
  std::set<unsigned> slots;
  for (size_t i = 0; i < sql.size();) {
    if (sql.compare(i, 2, "--") == 0) {
      auto end = sql.find('\n', i + 2);
      i = end == std::string::npos ? sql.size() : end + 1;
      continue;
    }
    if (sql.compare(i, 2, "/*") == 0) {
      unsigned depth = 1;
      i += 2;
      while (i < sql.size() && depth) {
        if (sql.compare(i, 2, "/*") == 0) {
          ++depth;
          i += 2;
        } else if (sql.compare(i, 2, "*/") == 0) {
          --depth;
          i += 2;
        } else
          ++i;
      }
      if (depth)
        fail("unterminated SQL comment");
      continue;
    }
    if (sql[i] == '\'' || sql[i] == '"') {
      const char quote = sql[i];
      const bool escaped =
          quote == '\'' &&
          (legacy_strings ||
           (i > 0 && (sql[i - 1] == 'e' || sql[i - 1] == 'E') &&
            (i == 1 || !ident(static_cast<unsigned char>(sql[i - 2])))));
      ++i;
      bool closed = false;
      while (i < sql.size()) {
        if (escaped && sql[i] == '\\') {
          i += i + 1 < sql.size() ? 2 : 1;
          continue;
        }
        if (sql[i] == quote) {
          if (i + 1 < sql.size() && sql[i + 1] == quote) {
            i += 2;
            continue;
          }
          ++i;
          closed = true;
          break;
        }
        ++i;
      }
      if (!closed)
        fail("unterminated SQL quoted text");
      continue;
    }
    if (sql[i] == '$' &&
        (i == 0 || !ident(static_cast<unsigned char>(sql[i - 1])))) {
      if (i + 1 < sql.size() && sql[i + 1] >= '0' && sql[i + 1] <= '9') {
        unsigned n = 0;
        ++i;
        while (i < sql.size() && sql[i] >= '0' && sql[i] <= '9') {
          n = n * 10 + static_cast<unsigned>(sql[i] - '0');
          if (n > 10000)
            fail("parameter count limit exceeded");
          ++i;
        }
        if (!n)
          fail("parameter indexes start at $1");
        slots.insert(n);
        continue;
      }
      size_t end = i + 1;
      if (end < sql.size() && first(static_cast<unsigned char>(sql[end]))) {
        ++end;
        while (end < sql.size() && sql[end] != '$' &&
               ident(static_cast<unsigned char>(sql[end])))
          ++end;
      }
      if (end < sql.size() && sql[end] == '$') {
        const auto tag = sql.substr(i, end - i + 1);
        const auto close = sql.find(tag, end + 1);
        if (close == std::string::npos)
          fail("unterminated SQL dollar quote");
        i = close + tag.size();
        continue;
      }
    }
    ++i;
  }
  return slots;
}
inline void validate_parameters(const std::string &sql, size_t count,
                                bool legacy_strings) {
  const auto slots = parameter_slots(sql, legacy_strings);
  if (slots.size() != count || (!slots.empty() && *slots.rbegin() != count))
    fail("parameter count mismatch; use every positional $1 through $n binding "
         "exactly by index");
}
} // namespace axon::postgresql
