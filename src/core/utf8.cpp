#include "core/utf8.hpp"

#include <algorithm>
#include <cstddef>

namespace jumpring {
namespace {

// The size of the character that `text` starts with, 1 to 4 bytes. 0 if it's
// not valid UTF-8, or if `text` is empty.
std::size_t character_size(std::string_view text) {
  const auto byte = [&](std::size_t i) {
    return i < text.size() ? static_cast<unsigned char>(text[i]) : 0U;
  };
  const auto continues = [&](std::size_t i) {
    return byte(i) >= 0x80 && byte(i) <= 0xBF;
  };
  const unsigned first = byte(0);
  const unsigned second = byte(1);
  if (first < 0x80) {
    return text.empty() ? 0 : 1;
  }
  // C0 and C1 would be characters that fit in one byte.
  if (first >= 0xC2 && first <= 0xDF) {
    return continues(1) ? 2 : 0;
  }
  if (first >= 0xE0 && first <= 0xEF) {
    const bool too_long = first == 0xE0 && second < 0xA0;
    const bool surrogate = first == 0xED && second > 0x9F;
    return continues(1) && continues(2) && !too_long && !surrogate ? 3 : 0;
  }
  if (first >= 0xF0 && first <= 0xF4) {
    const bool too_long = first == 0xF0 && second < 0x90;
    const bool too_high = first == 0xF4 && second > 0x8F; // above U+10FFFF
    return continues(1) && continues(2) && continues(3) && !too_long &&
                   !too_high
               ? 4
               : 0;
  }
  return 0;
}

} // namespace

std::string replace_invalid_utf8(std::string_view text) {
  std::string result;
  result.reserve(text.size());
  while (!text.empty()) {
    const std::size_t size = character_size(text);
    if (size == 0) {
      result += "\xEF\xBF\xBD"; // U+FFFD
      text.remove_prefix(1);
    } else {
      result += text.substr(0, size);
      text.remove_prefix(size);
    }
  }
  return result;
}

std::string shorten_utf8(std::string_view text, std::size_t max) {
  std::size_t cut = 0; // where the last character that may stay starts
  std::size_t position = 0;
  for (std::size_t count = 0; position < text.size(); ++count) {
    if (count == max) {
      return std::string(text.substr(0, cut)) + "\xE2\x80\xA6"; // U+2026
    }
    cut = position;
    position += std::max<std::size_t>(character_size(text.substr(position)), 1);
  }
  return std::string(text);
}

} // namespace jumpring
