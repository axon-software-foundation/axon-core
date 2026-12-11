#include "data_wire.h"
#include "diagnostic_text.h"
#include <iostream>
#include <stdexcept>

int main() {
  using axon::postgresql::diagnostic_text;
  auto require = [](bool ok) {
    if (!ok)
      throw std::runtime_error("diagnostic text regression");
  };
  try {
    const std::string utf8 =
        "SqlError: postgresql: autenticación fallida — 用户 🐘\r\n";
    require(diagnostic_text(utf8) == utf8);
    const auto raw = std::string("autentificaci") + char(0xF3) + "n";
    require(diagnostic_text(raw) == "autentificaci\\xF3n");
    require(diagnostic_text(std::string("a\0b", 3)) == "a\\x00b");
    for (const std::string &raw_value :
         {std::string("\xC0\xAF", 2), std::string("\xED\xA0\x80", 3),
          std::string("\xF4\x90\x80\x80", 4), std::string("\xE2\x82", 2)}) {
      const auto safe = diagnostic_text(raw_value);
      auto frame = axon::data_wire::envelope();
      frame.dict["error"] = axon::data_wire::str(safe);
      require(
          axon::json_parse(axon::json_stringify(frame, 0)).dict.at("error").s ==
          safe);
    }
    std::string bytes;
    for (unsigned i = 0; i < 256; ++i)
      bytes += static_cast<char>(i);
    auto safe = diagnostic_text(bytes);
    require(
        axon::json_parse(axon::json_stringify(axon::data_wire::str(safe), 0))
            .s == safe);
    std::cout << "PASS diagnostic UTF-8 preservation, raw-byte escaping and "
                 "JSON publication\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
