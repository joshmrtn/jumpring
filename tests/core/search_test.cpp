#include "core/search.hpp"

#include "doctest/doctest.h"

#include <string>
#include <vector>

using jumpring::Id;
using jumpring::Item;
using jumpring::Search;
using jumpring::Timestamp;

namespace {

Item example() {
  return {.id = Id::parse("A4K00000").value(),
          .title = "Fix the login page",
          .author = "alice",
          .summary = "Session cookie expires",
          .description = "Seen in Firefox.\nIt keeps the write\n  lock.\n",
          .comments = {{.time = Timestamp::parse("[2026-12-20 Sun]").value(),
                        .author = "bob",
                        .body = "Chrome too.\r\nSee #B7Q00000.\r\n"},
                       {.time = Timestamp::parse("[2026-12-21 Mon]").value(),
                        .body = "Caf\u00e9 wifi only\n"}}};
}

bool found(const std::vector<std::string>& terms) {
  return Search(terms).matches(example());
}

} // namespace

TEST_CASE("a search looks in the title, summary, description and comments") {
  CHECK(found({"login"}));
  CHECK(found({"cookie"}));
  CHECK(found({"Firefox"}));
  CHECK(found({"Chrome"}));
  CHECK(found({"wifi"}));
  CHECK_FALSE(found({"Safari"}));
}

TEST_CASE("a search needs every term, in any order and any field") {
  CHECK(found({"wifi", "firefox", "login"}));
  CHECK_FALSE(found({"login", "Safari"}));
}

TEST_CASE("a search finds parts of words") {
  CHECK(found({"expir"}));
  CHECK(found({"ogi"}));
  CHECK(found({"#B7Q"}));
}

TEST_CASE("a search ignores the case of ASCII letters") {
  CHECK(found({"LOGIN"}));
  CHECK(found({"firefox"}));
  CHECK(found({"caf\u00e9"}));
  CHECK_FALSE(found({"CAF\u00c9"}));
}

TEST_CASE("a phrase is found across line breaks and extra blanks") {
  CHECK(found({"the write lock"}));
  CHECK(found({"write \t lock"}));
  CHECK(found({"chrome too. see"}));
  CHECK(found({"  login  "}));
  CHECK_FALSE(found({"lock write"}));
}

TEST_CASE("a phrase isn't found across two fields") {
  CHECK_FALSE(found({"page session"}));
  CHECK_FALSE(found({"expires seen"}));
  CHECK_FALSE(found({"#B7Q00000. caf\u00e9"}));
}

TEST_CASE("a search doesn't look at authors") {
  CHECK_FALSE(found({"alice"}));
  CHECK_FALSE(found({"bob"}));
}
