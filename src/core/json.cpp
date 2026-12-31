#include "core/json.hpp"

#include "core/utf8.hpp"

#include <algorithm>
#include <stdexcept>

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

// Thrown and caught in this file only: it ends the parsing from any depth.
class SyntaxError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Adds a character to `text` in UTF-8. `code` is its number, U+0000 to
// U+10FFFF. The first byte says how many follow, and each of those holds 6
// bits.
void append_utf8(std::string& text, unsigned code) {
  const auto following = [&](unsigned shift) {
    return static_cast<char>(0x80U | ((code >> shift) & 0x3FU));
  };
  if (code < 0x80) {
    text += static_cast<char>(code);
  } else if (code < 0x800) {
    text += static_cast<char>(0xC0U | (code >> 6U));
    text += following(0);
  } else if (code < 0x10000) {
    text += static_cast<char>(0xE0U | (code >> 12U));
    text += following(6);
    text += following(0);
  } else {
    text += static_cast<char>(0xF0U | (code >> 18U));
    text += following(12);
    text += following(6);
    text += following(0);
  }
}

// A recursive descent parser: a function for each rule of the grammar, and
// they call each other for what's nested. Each one starts at position_, and
// leaves it after what it has read.
class Parser {
public:
  Parser(std::string_view text, std::size_t max_depth)
      : text_(text), max_depth_(max_depth) {}

  Json parse_document() {
    Json value = parse_value(0);
    if (position_ < text_.size()) {
      fail("expected nothing more", position_);
    }
    return value;
  }

private:
  [[noreturn]] static void fail(const std::string& message,
                                std::size_t position) {
    throw SyntaxError(message + " at byte " + std::to_string(position + 1));
  }

  // Whether the text goes on with `expected`. If so, goes past it.
  bool take(std::string_view expected) {
    const bool found = text_.substr(position_).starts_with(expected);
    position_ += found ? expected.size() : 0;
    return found;
  }

  void skip_space() {
    position_ =
        std::min(text_.find_first_not_of(" \t\r\n", position_), text_.size());
  }

  // Reads a value and the space around it. `depth` is how many arrays and
  // objects it's in.
  Json parse_value(std::size_t depth) {
    skip_space();
    const std::size_t start = position_;
    Json value;
    if (take("null")) {
      value.kind = Json::Kind::null;
    } else if (take("true")) {
      value.kind = Json::Kind::boolean;
      value.boolean = true;
    } else if (take("false")) {
      value.kind = Json::Kind::boolean;
    } else if (take("\"")) {
      value.kind = Json::Kind::string;
      value.text = parse_string();
    } else if (take("[") || take("{")) {
      if (depth == max_depth_) {
        fail("nested deeper than " + std::to_string(max_depth_) + " levels",
             start);
      }
      value = text_[start] == '[' ? parse_array(depth + 1)
                                  : parse_object(depth + 1);
    } else {
      value.kind = Json::Kind::number;
      value.text = parse_number();
    }
    skip_space();
    return value;
  }

  // After the [.
  Json parse_array(std::size_t depth) {
    Json array;
    array.kind = Json::Kind::array;
    skip_space();
    if (take("]")) {
      return array;
    }
    do {
      array.elements.push_back(parse_value(depth));
    } while (take(","));
    if (!take("]")) {
      fail("expected , or ]", position_);
    }
    return array;
  }

  // After the {.
  Json parse_object(std::size_t depth) {
    Json object;
    object.kind = Json::Kind::object;
    skip_space();
    if (take("}")) {
      return object;
    }
    do {
      skip_space();
      if (!take("\"")) {
        fail("expected a key in quotes", position_);
      }
      object.keys.push_back(parse_string());
      skip_space();
      if (!take(":")) {
        fail("expected :", position_);
      }
      object.elements.push_back(parse_value(depth));
    } while (take(","));
    if (!take("}")) {
      fail("expected , or }", position_);
    }
    return object;
  }

  // -12.50e+3, as it's written.
  std::string parse_number() {
    const std::size_t start = position_;
    const bool negative = take("-");
    if (!negative && !at_digit()) {
      fail("expected a value", start);
    }
    // No other digit can follow a 0 at the start.
    if (!take("0")) {
      skip_digits();
    }
    if (take(".")) {
      skip_digits();
    }
    if (take("e") || take("E")) {
      if (!take("+")) {
        take("-");
      }
      skip_digits();
    }
    return std::string(text_.substr(start, position_ - start));
  }

  [[nodiscard]] bool at_digit() const {
    return position_ < text_.size() && text_[position_] >= '0' &&
           text_[position_] <= '9';
  }

  // One digit or more.
  void skip_digits() {
    if (!at_digit()) {
      fail("expected a digit", position_);
    }
    while (at_digit()) {
      ++position_;
    }
  }

  // The text of a string, after the opening quote.
  std::string parse_string() {
    std::string result;
    while (!take("\"")) {
      if (position_ == text_.size()) {
        fail("expected a closing quote", position_);
      }
      const char c = text_[position_];
      if (static_cast<unsigned char>(c) < 0x20) {
        fail("expected an escape for a control character", position_);
      }
      if (c == '\\') {
        parse_escape(result);
      } else {
        result += c;
        ++position_;
      }
    }
    return result;
  }

  // Adds the character that an escape stands for to `result`.
  void parse_escape(std::string& result) {
    // What follows the backslash, and what each of them means.
    constexpr std::string_view letters = R"("\/bfnrt)";
    constexpr std::string_view meanings = "\"\\/\b\f\n\r\t";
    const std::size_t start = position_;
    if (take("\\u")) {
      append_utf8(result, parse_code(start));
      return;
    }
    const std::size_t i = start + 1 < text_.size()
                              ? letters.find(text_[start + 1])
                              : std::string_view::npos;
    if (i == std::string_view::npos) {
      fail("expected a valid escape", start);
    }
    result += meanings[i];
    position_ += 2;
  }

  // The number of the character in a \u escape, after the \u. `start` is where
  // the escape starts.
  //
  // Four digits only go up to U+FFFF. A higher character is written as a
  // surrogate pair, as in UTF-16: \uD83D\uDE00. Its number minus 0x10000 has 20
  // bits: the first half holds the upper 10, the second half the lower 10.
  unsigned parse_code(std::size_t start) {
    const unsigned first = parse_hex();
    if (first < 0xD800 || first > 0xDFFF) {
      return first;
    }
    if (first <= 0xDBFF && take("\\u")) {
      const unsigned second = parse_hex();
      if (second >= 0xDC00 && second <= 0xDFFF) {
        return 0x10000 + ((first - 0xD800) << 10U) + (second - 0xDC00);
      }
    }
    fail("expected a whole surrogate pair", start);
  }

  // Four hex digits.
  unsigned parse_hex() {
    const std::size_t start = position_;
    unsigned value = 0;
    for (; position_ < start + 4; ++position_) {
      constexpr std::string_view digits = "0123456789abcdefABCDEF";
      const std::size_t i = position_ < text_.size()
                                ? digits.find(text_[position_])
                                : std::string_view::npos;
      if (i == std::string_view::npos) {
        fail("expected four hex digits", start);
      }
      // A to F come 6 places after a to f.
      value = value * 16 + static_cast<unsigned>(i < 16 ? i : i - 6);
    }
    return value;
  }

  std::string_view text_;
  std::size_t max_depth_;
  std::size_t position_ = 0;
};

} // namespace

const Json* Json::find(std::string_view key) const {
  for (std::size_t i = keys.size(); i > 0; --i) {
    if (keys[i - 1] == key) {
      return &elements[i - 1];
    }
  }
  return nullptr;
}

ParsedJson parse_json(std::string_view text, const JsonLimits& limits) {
  ParsedJson result;
  if (text.size() > limits.max_size) {
    result.error =
        "it's larger than " + std::to_string(limits.max_size) + " bytes";
    return result;
  }
  if (replace_invalid_utf8(text) != text) {
    result.error = "it's not valid UTF-8";
    return result;
  }
  try {
    result.value = Parser(text, limits.max_depth).parse_document();
  } catch (const SyntaxError& error) {
    result.error = error.what();
  }
  return result;
}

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
