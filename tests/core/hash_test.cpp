#include "core/hash.hpp"

#include "doctest/doctest.h"

#include <string_view>

using jumpring::content_hash;

TEST_CASE("content_hash is 64-bit FNV-1a") {
  // From the test values that its authors published.
  CHECK(content_hash("") == 0xcbf29ce484222325);
  CHECK(content_hash("a") == 0xaf63dc4c8601ec8c);
  CHECK(content_hash("foobar") == 0x85944171f73967e8);
}

TEST_CASE("content_hash counts every byte") {
  using namespace std::string_view_literals;
  CHECK(content_hash("a\n") != content_hash("a\r\n"));
  CHECK(content_hash("a\0b"sv) != content_hash("a\0c"sv));
  // Not ASCII: char is signed on some systems and unsigned on others.
  CHECK(content_hash("\xff") == 0xaf64724c8602eb6e);
}
