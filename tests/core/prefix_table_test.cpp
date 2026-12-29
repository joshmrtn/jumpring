#include "core/prefix_table.hpp"

#include "doctest/doctest.h"

#include <random>
#include <string>
#include <string_view>
#include <vector>

using jumpring::Id;
using jumpring::PrefixTable;

namespace {

Id id(std::string_view text) { return Id::parse(text).value(); }

// resolve()'s matches as text, so a failing CHECK prints them.
std::string matches(const PrefixTable& table, std::string_view prefix) {
  std::string joined;
  for (const Id& match : table.resolve(prefix)) {
    joined += joined.empty() ? "" : " ";
    joined += match.text();
  }
  return joined;
}

} // namespace

TEST_CASE("PrefixTable sorts its IDs and drops duplicates") {
  const PrefixTable table({id("B0000000"), id("A0000000"), id("B0000000")});
  REQUIRE(table.ids().size() == 2);
  CHECK(table.ids()[0] == id("A0000000"));
  CHECK(table.ids()[1] == id("B0000000"));
}

TEST_CASE("PrefixTable::resolve returns every ID with the prefix") {
  const PrefixTable table(
      {id("A4JZZZZZ"), id("A4K00000"), id("A4KZZZZZ"), id("A4M00000")});
  CHECK(matches(table, "A4J") == "A4JZZZZZ");
  CHECK(matches(table, "A4K") == "A4K00000 A4KZZZZZ");
  CHECK(matches(table, "A4KZ") == "A4KZZZZZ");
  CHECK(matches(table, "A4K00000") == "A4K00000");
  CHECK(matches(table, "A") == "A4JZZZZZ A4K00000 A4KZZZZZ A4M00000");
}

TEST_CASE("PrefixTable::resolve ignores case") {
  const PrefixTable table({id("A4K7QZ2M")});
  CHECK(matches(table, "a4k7") == "A4K7QZ2M");
}

TEST_CASE("PrefixTable::resolve finds nothing for unknown or invalid text") {
  const PrefixTable table({id("A1000000"), id("A4K7QZ2M")});
  CHECK(matches(table, "B") == "");
  CHECK(matches(table, "A4M") == "");
  CHECK(matches(table, "") == "");
  CHECK(matches(table, "#A4K") == "");
  CHECK(matches(table, "AL") == ""); // not read as A1
  CHECK(matches(table, "A4K7QZ2M2") == "");
  CHECK(matches(PrefixTable({}), "A4K") == "");
}

TEST_CASE("PrefixTable::handle is the shortest unique prefix, minimum 3") {
  const PrefixTable table({id("A4K7QZ2M"), id("B4K00000"), id("B4KK0000"),
                           id("C0000000"), id("C0000001")});
  CHECK(table.handle(id("A4K7QZ2M")) == "A4K");
  CHECK(table.handle(id("B4K00000")) == "B4K0");
  CHECK(table.handle(id("B4KK0000")) == "B4KK");
  CHECK(table.handle(id("C0000000")) == "C0000000");
  CHECK(table.handle(id("C0000001")) == "C0000001");
}

TEST_CASE("PrefixTable::handle works for an ID that isn't in the table") {
  const PrefixTable table({id("A4K7QZ2M")});
  CHECK(table.handle(id("B0000000")) == "B00");
  CHECK(table.handle(id("A4K00000")) == "A4K0");
}

TEST_CASE("Every handle resolves to its own ID and can't be shorter") {
  // Enough IDs that many share their first 3 characters.
  std::mt19937_64 rng(5);
  std::vector<Id> ids;
  ids.reserve(20'000);
  for (int i = 0; i < 20'000; ++i) {
    ids.push_back(Id::generate(rng, {}));
  }
  const PrefixTable table(ids);

  for (const Id& each : table.ids()) {
    std::string handle = table.handle(each);
    REQUIRE(matches(table, handle) == each.text());
    if (handle.size() > Id::min_handle_length) {
      handle.pop_back();
      REQUIRE(table.resolve(handle).size() > 1);
    }
  }
}
