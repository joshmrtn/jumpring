#include "core/json.hpp"

#include "doctest/doctest.h"

#include <string>

using jumpring::json_string;

TEST_CASE("json_string puts quotes around the text") {
  CHECK(json_string("") == R"("")");
  CHECK(json_string("Fix the login page") == R"("Fix the login page")");
}

TEST_CASE("json_string escapes quotes and backslashes") {
  CHECK(json_string(R"(say "hi")") == R"("say \"hi\"")");
  CHECK(json_string(R"(C:\new)") == R"("C:\\new")");
  // Text that looks like an escape is still just text.
  CHECK(json_string(R"(\u0041)") == R"("\\u0041")");
}

TEST_CASE("json_string escapes every control character") {
  CHECK(json_string("a\nb\tc\r\n") == R"("a\nb\tc\r\n")");
  CHECK(json_string("\b\f") == R"("\b\f")");
  // Those without a short escape. The first is a NUL in the middle of the text.
  CHECK(json_string(std::string{'a', '\0', 'b'}) == R"("a\u0000b")");
  CHECK(json_string("\x01\x0F\x10\x1F") == R"("\u0001\u000f\u0010\u001f")");
  for (char c = 0; c < 0x20; ++c) {
    CAPTURE(static_cast<int>(c));
    CHECK(json_string(std::string(1, c)).starts_with("\"\\"));
  }
}

TEST_CASE("json_string leaves other characters alone") {
  // JSON allows a slash and DEL (U+007F) without an escape.
  CHECK(json_string("a/b \x7F") == "\"a/b \x7F\"");
  // é, € and an emoji: 2, 3 and 4 bytes.
  const std::string text = "\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80";
  CHECK(json_string(text) == '"' + text + '"');
}

TEST_CASE("json_string replaces invalid UTF-8") {
  CHECK(json_string("caf\xE9") == "\"caf\xEF\xBF\xBD\"");
  // A character that was cut off doesn't take the closing quote with it.
  CHECK(json_string("\xE2\x82") == "\"\xEF\xBF\xBD\xEF\xBF\xBD\"");
}
