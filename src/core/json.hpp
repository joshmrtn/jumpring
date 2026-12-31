#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

// A value read from JSON.
struct Json {
  enum class Kind { null, boolean, number, string, array, object };

  Kind kind = Kind::null;
  bool boolean = false;
  // A string's text, with its escapes resolved, or a number as it was written:
  // nothing here does arithmetic, and this way no digits are lost.
  std::string text = {};
  std::vector<Json> elements = {};    // an array's or object's values, in order
  std::vector<std::string> keys = {}; // an object's: one for each element

  // The value of this key, or null if there's none or this isn't an object. If
  // the key is there more than once, the last one counts, as in JavaScript.
  [[nodiscard]] const Json* find(std::string_view key) const;
};

struct JsonLimits {
  std::size_t max_size;  // of the text, in bytes
  std::size_t max_depth; // of arrays and objects in each other: [[1]] is 2
};

struct ParsedJson {
  std::optional<Json> value = {}; // nothing if there's an error
  std::string error = {};         // what's wrong and where
};

// Reads one JSON value (RFC 8259). Text that isn't valid JSON is rejected as a
// whole. So is half of a surrogate pair, such as \uD83D on its own: the grammar
// allows it, but UTF-8 can't express it.
ParsedJson parse_json(std::string_view text, const JsonLimits& limits);

// `text` as a JSON string, with the quotes around it. The result is always
// valid JSON: quotes, backslashes and control characters are escaped, and
// invalid UTF-8 becomes U+FFFD. Other characters, such as é, stay as they are.
std::string json_string(std::string_view text);

} // namespace jumpring
