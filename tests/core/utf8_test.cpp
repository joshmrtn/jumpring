#include "core/utf8.hpp"

#include "doctest/doctest.h"

#include <string>

using jumpring::replace_invalid_utf8;
using jumpring::shorten_utf8;

namespace {

// U+FFFD, `count` times.
std::string replaced(int count) {
  std::string text;
  for (int i = 0; i < count; ++i) {
    text += "\xEF\xBF\xBD";
  }
  return text;
}

} // namespace

TEST_CASE("replace_invalid_utf8 keeps valid text") {
  CHECK(replace_invalid_utf8("") == "");
  CHECK(replace_invalid_utf8("plain\ttext\n") == "plain\ttext\n");
  // The first and last character of each length, and those around the
  // surrogates.
  for (const std::string text : {"\x7F", "\xC2\x80", "\xDF\xBF", "\xE0\xA0\x80",
                                 "\xED\x9F\xBF", "\xEE\x80\x80", "\xEF\xBF\xBF",
                                 "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF"}) {
    CHECK(replace_invalid_utf8(text) == text);
    CHECK(replace_invalid_utf8("a" + text + "b") == "a" + text + "b");
  }
}

TEST_CASE("replace_invalid_utf8 replaces each byte that isn't UTF-8") {
  // é in Latin-1.
  CHECK(replace_invalid_utf8("caf\xE9!") == "caf" + replaced(1) + "!");
  // A continuation byte without a start.
  CHECK(replace_invalid_utf8("a\x80z") == "a" + replaced(1) + "z");
  // Bytes that are never used.
  CHECK(replace_invalid_utf8("\xFE\xFF") == replaced(2));
}

TEST_CASE("replace_invalid_utf8 replaces a character that was cut off") {
  CHECK(replace_invalid_utf8("\xE2\x82") == replaced(2));
  // What comes after it is kept.
  CHECK(replace_invalid_utf8("\xE2\x82z") == replaced(2) + "z");
  CHECK(replace_invalid_utf8("\xE2\xC3\xA9") == replaced(1) + "\xC3\xA9");
}

TEST_CASE("replace_invalid_utf8 replaces characters that UTF-8 forbids") {
  CHECK(replace_invalid_utf8("\xC0\xAF") == replaced(2));
  CHECK(replace_invalid_utf8("\xE0\x80\xAF") ==
        replaced(3)); // longer than needed
  CHECK(replace_invalid_utf8("\xF0\x80\x80\xAF") == replaced(4));
  CHECK(replace_invalid_utf8("\xED\xA0\x80") == replaced(3)); // a surrogate
  CHECK(replace_invalid_utf8("\xF4\x90\x80\x80") == replaced(4));
}

TEST_CASE("shorten_utf8 keeps a text that fits") {
  CHECK(shorten_utf8("", 1) == "");
  CHECK(shorten_utf8("a", 1) == "a");
  CHECK(shorten_utf8("abcd", 4) == "abcd");
  // Four characters, but nine bytes.
  CHECK(shorten_utf8("a\xC3\xA9\xE2\x82\xAC\xE2\x82\xAC", 4) ==
        "a\xC3\xA9\xE2\x82\xAC\xE2\x82\xAC");
}

TEST_CASE("shorten_utf8 ends a longer text with an ellipsis") {
  const std::string ellipsis = "\xE2\x80\xA6";
  CHECK(shorten_utf8("abcde", 4) == "abc" + ellipsis);
  CHECK(shorten_utf8("ab", 1) == ellipsis);
  // Never in the middle of a character.
  CHECK(shorten_utf8("a\xC3\xA9\xF0\x9F\x98\x80z", 3) ==
        "a\xC3\xA9" + ellipsis);
}

TEST_CASE("shorten_utf8 counts an invalid byte as a character") {
  CHECK(shorten_utf8("\x80\x80\x80", 3) == "\x80\x80\x80");
  CHECK(shorten_utf8("\x80\x80\x80", 2) == "\x80\xE2\x80\xA6");
}
