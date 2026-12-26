#include "core/item_order.hpp"

#include "doctest/doctest.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

using jumpring::Id;
using jumpring::Item;
using jumpring::Kind;
using jumpring::Status;
using jumpring::Timestamp;

namespace {

std::optional<Timestamp> time(const std::string& text) {
  return text.empty() ? std::nullopt : Timestamp::parse(text);
}

Item todo(const std::string& title, std::optional<int> priority,
          const std::string& deadline = "", const std::string& created = "") {
  return {.id = Id::parse("A0000000").value(),
          .title = title,
          .status = Status::todo,
          .kind = Kind::todo,
          .priority = priority,
          .deadline = time(deadline),
          .created = time(created)};
}

Item note(const std::string& title, const std::string& created) {
  return {.id = Id::parse("A0000000").value(),
          .title = title,
          .created = time(created)};
}

// The titles in order, whichever order the items came in.
std::string sorted(std::vector<Item> items) {
  std::string first;
  for (int i = 0; i < 2; ++i) {
    std::ranges::sort(items, jumpring::goes_above);
    std::string titles;
    for (const Item& item : items) {
      titles += (titles.empty() ? "" : " ") + item.title;
    }
    if (i == 0) {
      first = titles;
      std::ranges::reverse(items);
    } else {
      CHECK(titles == first);
    }
  }
  return first;
}

} // namespace

TEST_CASE("TODOs go by priority first, and none counts as 2") {
  CHECK(sorted({todo("low", 3, "<2026-01-01>"),
                todo("none", std::nullopt, "<2026-01-02>"),
                todo("medium", 2, "<2026-01-03>"),
                todo("high", 1, "<2026-01-04>")}) == "high none medium low");
}

TEST_CASE("TODOs with the same priority go by deadline, the earliest first") {
  CHECK(sorted({todo("never", 1, "", "[2026-01-01]"),
                todo("evening", 1, "<2026-01-02 18:00>", "[2026-01-02]"),
                todo("morning", 1, "<2026-01-02 09:00>", "[2026-01-03]"),
                todo("before", 1, "<2026-01-01 23:00>", "[2026-01-04]")}) ==
        "before morning evening never");
}

TEST_CASE("TODOs without a deadline go by age, the oldest first") {
  CHECK(sorted({todo("unknown", 1), todo("new", 1, "", "[2026-01-02 10:00]"),
                todo("old", 1, "", "[2026-01-02 09:00]")}) ==
        "old new unknown");
}

TEST_CASE("notes go below all TODOs, the newest first") {
  CHECK(sorted({note("unknown", ""), note("old", "[2026-01-01 09:00]"),
                note("new", "[2026-01-02 09:00]"), todo("todo", 3)}) ==
        "todo new old unknown");
}

TEST_CASE("finished items go below open ones, the last closed first") {
  const auto finished = [](Item item, Status status,
                           const std::string& closed) {
    item.status = status;
    item.closed = time(closed);
    return item;
  };
  CHECK(sorted(
            {finished(todo("unknown", 1), Status::done, ""),
             finished(todo("old", 1), Status::done, "[2026-01-01 09:00]"),
             finished(note("newer", ""), Status::dropped, "[2026-01-02 09:00]"),
             finished(todo("newest", 3), Status::dropped, "[2026-01-02 10:00]"),
             note("note", ""), todo("todo", 3)}) ==
        "todo note newest newer old unknown");
}

TEST_CASE("the ID decides if all else is the same") {
  Item other = todo("second", 1);
  other.id = Id::parse("B0000000").value();
  CHECK(sorted({other, todo("first", 1)}) == "first second");
}
