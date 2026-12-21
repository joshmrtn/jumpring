#include "core/id.hpp"

#include "doctest/doctest.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

using jumpring::Id;

namespace {

constexpr std::string_view alphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

// One ID for every 3-character prefix a generated ID may have, sorted.
std::vector<Id> one_id_per_short_prefix() {
  std::vector<Id> ids;
  for (std::size_t a = 0; a < 32; ++a) {
    for (std::size_t b = 0; b < 32; ++b) {
      for (std::size_t c = 0; c < 32; ++c) {
        if (a < 10 && b < 10 && c < 10) {
          continue; // all digits: never generated
        }
        const std::string text{alphabet[a], alphabet[b], alphabet[c]};
        ids.push_back(Id::parse(text + "00000").value());
      }
    }
  }
  return ids;
}

std::string prefix(const Id& id, std::size_t length) {
  return std::string(id.text().substr(0, length));
}

} // namespace

TEST_CASE("Id::parse accepts 8 Crockford characters in either case") {
  const std::optional<Id> id = Id::parse("a48k7qz2");
  REQUIRE(id.has_value());
  CHECK(id->text() == "A48K7QZ2");
  CHECK(id == Id::parse("A48K7QZ2"));
  CHECK(Id::parse("01234567").has_value()); // valid, just never generated
}

TEST_CASE("Id::parse rejects anything else") {
  CHECK_FALSE(Id::parse("").has_value());
  CHECK_FALSE(Id::parse("A48K7QZ").has_value());
  CHECK_FALSE(Id::parse("A48K7QZ22").has_value());
  CHECK_FALSE(Id::parse("#A48K7QZ").has_value());
  CHECK_FALSE(Id::parse("A48K 7QZ").has_value());
  CHECK_FALSE(Id::parse("A48K7Q\xC3\xA9").has_value());
}

TEST_CASE("Id::parse rejects lookalike letters instead of converting them") {
  for (const char letter : std::string_view("ILOUilou")) {
    CAPTURE(letter);
    CHECK_FALSE(Id::parse(std::string("A48K7QZ") + letter).has_value());
  }
}

TEST_CASE("Ids sort like their text and hash by value") {
  const Id low = Id::parse("9ZZZZZZZ").value();
  const Id high = Id::parse("A0000000").value();
  CHECK(low < high);

  const std::unordered_set<Id> ids{low, high, low};
  CHECK(ids.size() == 2);
}

TEST_CASE("Id::generate is deterministic for a given seed") {
  std::mt19937_64 first(42);
  std::mt19937_64 second(42);
  CHECK(Id::generate(first, {}) == Id::generate(second, {}));
}

TEST_CASE("Id::generate returns valid IDs whose prefix has a letter") {
  std::mt19937_64 rng(1);
  for (int i = 0; i < 10'000; ++i) {
    const Id id = Id::generate(rng, {});
    REQUIRE(Id::parse(id.text()) == id);
    REQUIRE(prefix(id, 3).find_first_not_of("0123456789") != std::string::npos);
  }
}

TEST_CASE("Id::generate finds the last free 3-character prefix") {
  std::vector<Id> taken = one_id_per_short_prefix();
  REQUIRE(taken.size() == 31'768);
  std::erase(taken, Id::parse("A4800000").value());

  std::mt19937_64 rng(2);
  CHECK(prefix(Id::generate(rng, taken), 3) == "A48");
}

TEST_CASE("Id::generate moves to 4 characters once 3 are used up") {
  std::vector<Id> taken = one_id_per_short_prefix();
  std::unordered_set<std::string> used;
  for (const Id& id : taken) {
    used.insert(prefix(id, 4));
  }

  std::mt19937_64 rng(3);
  for (int i = 0; i < 1'000; ++i) {
    const Id id = Id::generate(rng, taken);
    REQUIRE(used.insert(prefix(id, 4)).second);
    REQUIRE(prefix(id, 3).find_first_not_of("0123456789") != std::string::npos);
    taken.insert(std::ranges::upper_bound(taken, id), id);
  }
}

TEST_CASE("Shared and all-digit prefixes don't count as used up") {
  // As many IDs as there are usable prefixes, but A48 is still free: one ID
  // shares another's prefix, as after syncing two machines.
  std::vector<Id> taken = one_id_per_short_prefix();
  std::ranges::replace(taken, Id::parse("A4800000").value(),
                       Id::parse("A4700001").value());
  taken.push_back(Id::parse("12300000").value());
  std::ranges::sort(taken);

  std::mt19937_64 rng(4);
  CHECK(prefix(Id::generate(rng, taken), 3) == "A48");
}
