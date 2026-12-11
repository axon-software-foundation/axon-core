#pragma once
#include <string>
#include <string_view>

namespace axon::postgresql {
// libpq can report pre-authentication/OS errors before a UTF-8 session exists.
// Keep valid UTF-8 verbatim; preserve unknown bytes as visible ASCII escapes.
// This applies to diagnostics only, never to SQL values or user documents.
inline std::string diagnostic_text(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  static constexpr char hex[] = "0123456789ABCDEF";
  for (size_t i = 0; i < input.size();) {
    const auto lead = static_cast<unsigned char>(input[i]);
    size_t count = 0;
    unsigned cp = 0, minimum = 0;
    if (lead > 0 && lead < 0x80)
      count = 1;
    else if (lead >= 0xC2 && lead <= 0xDF) {
      count = 2;
      cp = lead & 0x1FU;
      minimum = 0x80;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
      count = 3;
      cp = lead & 0x0FU;
      minimum = 0x800;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
      count = 4;
      cp = lead & 0x07U;
      minimum = 0x10000;
    }
    bool valid = count && i + count <= input.size();
    for (size_t j = 1; valid && j < count; ++j) {
      const auto next = static_cast<unsigned char>(input[i + j]);
      if ((next & 0xC0U) != 0x80U)
        valid = false;
      else
        cp = (cp << 6U) | (next & 0x3FU);
    }
    if (valid && count > 1 &&
        (cp < minimum || cp > 0x10FFFFU || (cp >= 0xD800U && cp <= 0xDFFFU)))
      valid = false;
    if (valid) {
      out.append(input.substr(i, count));
      i += count;
    } else {
      out += "\\x";
      out += hex[lead >> 4U];
      out += hex[lead & 0x0FU];
      ++i;
    }
  }
  return out;
}
} // namespace axon::postgresql
