#include "parameter_scan.h"
#include <functional>
#include <iostream>
using namespace axon::postgresql;
int main() {
  int passed = 0, failed = 0;
  auto test = [&](const char *label, const std::function<void()> &f) {
    try {
      f();
      ++passed;
      std::cout << "PASS " << label << '\n';
    } catch (const std::exception &e) {
      ++failed;
      std::cerr << "FAIL " << label << ": " << e.what() << '\n';
    }
  };
  auto reject = [](const std::string &sql, size_t count, bool legacy = false) {
    try {
      validate_parameters(sql, count, legacy);
    } catch (const std::exception &) {
      return;
    }
    throw std::runtime_error("expected parameter rejection");
  };
  test("positional slots can be repeated and reordered",
       [] { validate_parameters("SELECT $2,$1,$2", 2, false); });
  test("SQL quoted text, comments and dollar bodies are opaque", [] {
    validate_parameters("SELECT '$9', \"$8\", $$ $7; $$, $body$ $6 $body$, $1 "
                        "-- $5\n /* $4 /* $3 */ */",
                        1, false);
  });
  test("escaped and standard string modes are distinguished", [] {
    validate_parameters("SELECT E'quote\\\' $9', $1", 1, false);
    validate_parameters("SELECT 'quote\\\' $9', $1", 1, true);
    validate_parameters("SELECT 'a\\', $1", 1, false);
  });
  test("identifiers with dollar characters are not parameters",
       [] { validate_parameters("SELECT value$1, café$2, $1", 1, false); });
  test("doubled quote escapes retain literal placeholders", [] {
    validate_parameters("SELECT 'it''s $9', \"a\"\"$8\", $1", 1, false);
  });
  test("unused, missing, sparse and zero slots fail", [&] {
    reject("SELECT 1", 1);
    reject("SELECT $1", 0);
    reject("SELECT $2", 2);
    reject("SELECT $0", 1);
  });
  test("large indexes and unterminated lexical constructs fail", [&] {
    reject("SELECT $10001", 1);
    reject("SELECT $12345678901234567890", 1);
    reject("SELECT 'open", 0);
    reject("SELECT $body$open", 0);
    reject("SELECT /* open", 0);
  });
  std::cout << passed << " passed, " << failed << " failed\n";
  return failed ? 1 : 0;
}
