#include "core/snapshot.hpp"

#include "doctest/doctest.h"

#include <algorithm>
#include <array>

using jumpring::Id;
using jumpring::Snapshot;

TEST_CASE("Snapshot finds items and unreadable files by ID, in any order") {
  const Id a = Id::parse("A48K7QZ2").value();
  const Id b = Id::parse("B7QM2D9X").value();
  const Id c = Id::parse("C2D4PP1A").value();
  const Id d = Id::parse("D0000000").value();
  const Snapshot snapshot({{.id = c, .title = "C"}, {.id = a, .title = "A"}},
                          {d, b});

  REQUIRE(snapshot.items().size() == 2);
  CHECK(snapshot.items()[0].id == a);
  CHECK(snapshot.items()[1].id == c);

  REQUIRE(snapshot.find(a) != nullptr);
  CHECK(snapshot.find(a)->title == "A");
  REQUIRE(snapshot.find(c) != nullptr);
  CHECK(snapshot.find(c)->title == "C");
  CHECK(snapshot.find(b) == nullptr);
  CHECK(snapshot.find(Id::parse("Z0000000").value()) == nullptr);

  CHECK(snapshot.is_unreadable(b));
  CHECK(snapshot.is_unreadable(d));
  CHECK_FALSE(snapshot.is_unreadable(a));

  CHECK(std::ranges::equal(snapshot.prefix_table().ids(),
                           std::array{a, b, c, d}));
}

TEST_CASE("Snapshot::with adds an item, or replaces what has its ID") {
  const Id a = Id::parse("A48K7QZ2").value();
  const Id b = Id::parse("B7QM2D9X").value();
  const Id c = Id::parse("C2D4PP1A").value();
  const Snapshot snapshot({{.id = b, .title = "B"}}, {c});

  const Snapshot added = snapshot.with({.id = a, .title = "A"});
  REQUIRE(added.items().size() == 2);
  CHECK(added.items()[0].id == a);
  CHECK(added.items()[1].id == b);
  CHECK(added.is_unreadable(c));

  const Snapshot replaced = snapshot.with({.id = b, .title = "New"});
  REQUIRE(replaced.items().size() == 1);
  CHECK(replaced.items()[0].title == "New");

  const Snapshot repaired = snapshot.with({.id = c, .title = "C"});
  CHECK(repaired.items().size() == 2);
  CHECK_FALSE(repaired.is_unreadable(c));

  // The original stays as it was.
  CHECK(snapshot.items().size() == 1);
  CHECK(snapshot.items()[0].title == "B");
}
