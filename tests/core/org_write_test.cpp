#include "core/org.hpp"

#include "doctest/doctest.h"
#include "fixture.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using jumpring::FilePath;
using jumpring::Id;
using jumpring::Item;
using jumpring::Kind;
using jumpring::parse_item;
using jumpring::Status;
using jumpring::Timestamp;
using jumpring::write_item;

namespace {

Item parse(const std::string& text) {
  std::optional<Item> item = parse_item(text).item;
  REQUIRE(item.has_value());
  return *item;
}

Item minimal_item() {
  const std::optional<Id> id = Id::parse("A48K7QZ2");
  REQUIRE(id.has_value());
  return {
      .id = *id, .title = "Title", .status = Status::todo, .kind = Kind::todo};
}

} // namespace

TEST_CASE("Canonical fixtures are written back byte for byte") {
  for (const std::string name :
       {"todo_full.org", "todo_minimal.org", "note.org"}) {
    const std::string text = read_fixture(name);
    CHECK(write_item(parse(text)) == text);
  }
}

TEST_CASE("The canonical form of any fixture reads as the same item") {
  int count = 0;
  for (const auto& entry :
       std::filesystem::directory_iterator("tests/fixtures")) {
    if (entry.path().extension() != ".org") {
      continue;
    }
    const std::string name = entry.path().filename().string();
    CAPTURE(name);
    const Item item = parse(read_fixture(name));
    const std::string text = write_item(item);
    CAPTURE(text);
    const std::optional<Item> again = parse_item(text).item;
    REQUIRE(again.has_value());
    CHECK(*again == item);
    ++count;
  }
  CHECK(count > 0);
}

TEST_CASE("Every field has its place in a new file") {
  Item item = minimal_item();
  item.status = Status::dropped;
  item.kind = Kind::note;
  item.priority = 1;
  item.tags = {"a", "b"};
  item.scheduled = Timestamp::parse("<2026-12-22 Tue +1w>");
  item.deadline = Timestamp::parse("<2027-01-05 Tue>");
  item.closed = Timestamp::parse("[2026-12-21 Mon 08:30]");
  item.created = Timestamp::parse("[2026-12-19 Sat 17:40]");
  item.last_repeat = Timestamp::parse("[2026-12-20 Sun 09:00]");
  item.author = "alice";
  item.summary = "Summary";
  item.needs = {item.id};
  item.projects = {"web", "my proj"};
  item.files = {{.path = "src/"}, {.path = "My Docs/"}};
  item.other_properties = {{.name = "STYLE", .value = "habit"},
                           {.name = "EMPTY", .value = ""}};
  item.logbook = "- Note taken on [2026-12-20 Sun 09:00]\n";
  item.description = "Description.\n";
  CHECK(write_item(item) ==
        "#+TODO: TODO | DONE DROPPED\n"
        "* DROPPED [#A] Title :a:b:\n"
        "SCHEDULED: <2026-12-22 Tue +1w> DEADLINE: <2027-01-05 Tue> "
        "CLOSED: [2026-12-21 Mon 08:30]\n"
        ":PROPERTIES:\n"
        ":JR_ID:    A48K7QZ2\n"
        ":CREATED:  [2026-12-19 Sat 17:40]\n"
        ":KIND:     note\n"
        ":AUTHOR:   alice\n"
        ":SUMMARY:  Summary\n"
        ":NEEDS:    A48K7QZ2\n"
        ":PROJECT:  web \"my proj\"\n"
        ":FILES:    src/ \"My Docs/\"\n"
        ":LAST_REPEAT: [2026-12-20 Sun 09:00]\n"
        ":STYLE:    habit\n"
        ":EMPTY:\n"
        ":END:\n"
        ":LOGBOOK:\n"
        "- Note taken on [2026-12-20 Sun 09:00]\n"
        ":END:\n"
        "Description.\n");
}

TEST_CASE("Text without a last newline gets one") {
  Item item = minimal_item();
  const std::string head = write_item(item);
  item.description = "Description.";
  const std::optional<Timestamp> time =
      Timestamp::parse("[2026-12-20 Sun 09:12]");
  REQUIRE(time.has_value());
  item.comments = {{.time = *time, .body = "First."},
                   {.time = *time, .author = "bob", .body = "Second."}};
  CHECK(write_item(item) == head + "Description.\n"
                                   "** Comments\n"
                                   "*** [2026-12-20 Sun 09:12]\n"
                                   "First.\n"
                                   "*** [2026-12-20 Sun 09:12] bob\n"
                                   "Second.\n");
}

TEST_CASE("File paths are written the way they're read") {
  // Each is already in the form jr writes.
  for (const std::string text :
       {"src/auth/", "infra:auth/", "~/.config/git/", "~/",
        "infra:", "\"My Docs/a  b.txt\"", "\"my proj:src/\"",
        "\"~/My Documents/\"", "\"tab\there\""}) {
    CAPTURE(text);
    const std::optional<FilePath> path = FilePath::parse(text);
    REQUIRE(path.has_value());
    CHECK(path->text() == text);
  }
}
