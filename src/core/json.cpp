#include "core/json.hpp"

#include "core/utf8.hpp"

namespace jumpring {
namespace {

// The escape for a character that can't be in a JSON string as it is. Empty if
// it can.
std::string escape(char c) {
  switch (c) {
  case '"':
    return R"(\")";
  case '\\':
    return R"(\\)";
  case '\b':
    return R"(\b)";
  case '\f':
    return R"(\f)";
  case '\n':
    return R"(\n)";
  case '\r':
    return R"(\r)";
  case '\t':
    return R"(\t)";
  default:
    break;
  }
  const auto byte = static_cast<unsigned char>(c);
  if (byte >= 0x20) {
    return "";
  }
  constexpr std::string_view digits = "0123456789abcdef";
  return std::string(R"(\u00)") + digits[byte / 16U] + digits[byte % 16U];
}

} // namespace

std::string json_string(std::string_view text) {
  std::string result = "\"";
  // Every byte of a longer UTF-8 character is 0x80 or higher, so going byte by
  // byte never escapes a part of one.
  for (const char c : replace_invalid_utf8(text)) {
    const std::string escaped = escape(c);
    if (escaped.empty()) {
      result += c;
    } else {
      result += escaped;
    }
  }
  result += '"';
  return result;
}

} // namespace jumpring
