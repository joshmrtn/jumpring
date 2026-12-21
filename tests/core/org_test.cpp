#include "core/org.hpp"

#include "doctest/doctest.h"

#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using jumpring::FilePath;
using jumpring::Finding;
using jumpring::Id;
using jumpring::Item;
using jumpring::Kind;
using jumpring::parse_item;
using jumpring::ParsedItem;
using jumpring::Property;
using jumpring::Status;
using jumpring::Timestamp;

namespace {

// `make test` runs from the repo root.
std::string read_fixture(const std::string& name) {
  CAPTURE(name);
  std::ifstream file("tests/fixtures/" + name, std::ios::binary);
  REQUIRE(file.is_open());
  return {std::istreambuf_iterator<char>(file), {}};
}

Item parse_clean(std::string_view text) {
  const ParsedItem parsed = parse_item(text);
  CHECK(parsed.findings.empty());
  REQUIRE(parsed.item.has_value());
  return *parsed.item;
}

// A small item with one heading and extra lines in its property drawer.
std::string item_text(const std::string& heading,
                      const std::string& properties = "") {
  return heading + "\n:PROPERTIES:\n:JR_ID: A48K7QZ2\n" + properties +
         ":END:\n";
}

std::vector<std::string> keys(const ParsedItem& parsed) {
  std::vector<std::string> result;
  result.reserve(parsed.findings.size());
  for (const Finding& finding : parsed.findings) {
    result.push_back(finding.key);
  }
  return result;
}

} // namespace

TEST_CASE("parse_item reads every part of a canonical TODO") {
  const Item item = parse_clean(read_fixture("todo_full.org"));
  CHECK(item.id == Id::parse("A48K7QZ2"));
  CHECK(item.title == "Save the auth conversation");
  CHECK(item.status == Status::todo);
  CHECK(item.kind == Kind::todo);
  CHECK(item.priority == 2);
  CHECK(item.scheduled == Timestamp::parse("<2026-12-22 Tue>"));
  CHECK(item.deadline == Timestamp::parse("<2027-01-05 Tue>"));
  CHECK_FALSE(item.closed.has_value());
  CHECK(item.created == Timestamp::parse("[2026-12-19 Sat 17:40]"));
  CHECK(item.author == "alice");
  CHECK(item.summary == "Capture the token-refresh decision before it's lost");
  REQUIRE(item.needs.size() == 2);
  CHECK(item.needs[0] == Id::parse("B7QM2D9X"));
  CHECK(item.needs[1] == Id::parse("C2D4PP1A"));
  CHECK(item.projects == std::vector<std::string>{"webapp"});
  REQUIRE(item.files.size() == 3);
  CHECK(item.files[0] == FilePath{.path = "src/auth/"});
  CHECK(item.files[1] == FilePath{.kind = FilePath::Kind::project,
                                  .project = "infra",
                                  .path = "auth/"});
  CHECK(item.files[2] ==
        FilePath{.kind = FilePath::Kind::home, .path = ".config/git/"});
  CHECK(item.other_properties.empty());
  CHECK(item.description ==
        "Free-form description. See #C2D4PP1A for the earlier attempt.\n"
        "\n"
        "** Plan\n"
        "- [ ] the user's own subheadings are part of the description\n"
        "\n");
  REQUIRE(item.comments.size() == 2);
  CHECK(item.comments[0].time == Timestamp::parse("[2026-12-20 Sun 09:12]"));
  CHECK(item.comments[0].author == "claude");
  CHECK(item.comments[0].body == "A comment.\n\nWith a second paragraph.\n");
  CHECK(item.comments[1].time == Timestamp::parse("[2026-12-21 Mon 10:00]"));
  CHECK_FALSE(item.comments[1].author.has_value());
  CHECK(item.comments[1].body == "No author on this one.\n");
}

TEST_CASE("parse_item leaves absent parts empty") {
  const Item item = parse_clean(read_fixture("todo_minimal.org"));
  CHECK(item.title == "Buy milk");
  CHECK(item.kind == Kind::todo);
  CHECK_FALSE(item.priority.has_value());
  CHECK_FALSE(item.scheduled.has_value());
  CHECK_FALSE(item.deadline.has_value());
  CHECK_FALSE(item.last_repeat.has_value());
  CHECK_FALSE(item.author.has_value());
  CHECK_FALSE(item.summary.has_value());
  CHECK(item.needs.empty());
  CHECK(item.projects.empty());
  CHECK(item.files.empty());
  CHECK(item.description.empty());
  CHECK(item.comments.empty());
}

TEST_CASE("parse_item reads a canonical note") {
  const Item item = parse_clean(read_fixture("note.org"));
  CHECK(item.title == "Auth refreshes tokens lazily");
  CHECK(item.status == Status::none);
  CHECK(item.kind == Kind::note);
  CHECK(item.description == "See docs/adr/0003.org.\n");
}

TEST_CASE("The keyword sets the status, and :KIND: tells notes from TODOs") {
  const auto parse = [](const std::string& heading,
                        const std::string& properties = "") {
    return parse_clean(item_text(heading, properties));
  };
  CHECK(parse("* DONE Title").status == Status::done);
  CHECK(parse("* DROPPED Title").status == Status::dropped);
  CHECK(parse("* DROPPED Title").kind == Kind::todo);
  CHECK(parse("* DROPPED Title", ":KIND: note\n").kind == Kind::note);
  CHECK(parse("* Title").kind == Kind::note);
  CHECK(parse("* TODOs for later").title == "TODOs for later");
  CHECK(parse("* TODOs for later").status == Status::none);
  CHECK(parse("* todo Title").title == "todo Title");
}

TEST_CASE("Priorities A to C are 1 to 3") {
  CHECK(parse_clean(item_text("* TODO [#A] Title")).priority == 1);
  CHECK(parse_clean(item_text("* TODO [#C] Title")).priority == 3);
  CHECK(parse_clean(item_text("* [#A] Title")).title == "Title");
  CHECK(parse_clean(item_text("* TODO [#tag] Title")).title == "[#tag] Title");
}

TEST_CASE("Properties jr doesn't know are kept, in order") {
  const Item item =
      parse_clean(item_text("* TODO Title", ":STYLE: habit\n:SUMMARY: First\n"
                                            ":SUMMARY: Second\n:EMPTY:\n"));
  CHECK(item.summary == "First"); // as org does with duplicates
  CHECK(item.other_properties == std::vector<Property>{{"STYLE", "habit"},
                                                       {"SUMMARY", "Second"},
                                                       {"EMPTY", ""}});
}

TEST_CASE("A subheading after Comments is part of the description") {
  const Item item = parse_clean(item_text("* TODO Title") +
                                "Before.\n** Comments\n"
                                "*** [2026-12-20 Sun 09:12]\nComment.\n"
                                "**** Deeper\n** Plan\nAfter.\n");
  CHECK(item.description == "Before.\n** Plan\nAfter.\n");
  REQUIRE(item.comments.size() == 1);
  CHECK(item.comments[0].body == "Comment.\n**** Deeper\n");
}

TEST_CASE("A last line without a newline is read") {
  CHECK(parse_clean(item_text("* TODO Title") + "End").description == "End");
}

TEST_CASE("Values that can't be read are reported and left out") {
  const ParsedItem parsed =
      parse_item("* TODO [#D] Title\n"
                 "SCHEDULED: <2026-02-30 Mon> DEADLINE: <2027-01-05 Tue>\n"
                 ":PROPERTIES:\n:JR_ID: A48K7QZ2\n:CREATED: yesterday\n"
                 ":NEEDS: B7QM2D9X nope\n:KIND: idea\n"
                 ":FILES: /etc/hosts C:/Windows src/\n:END:\n"
                 "** Comments\nStray.\n*** no date\n");
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->title == "Title");
  CHECK_FALSE(parsed.item->priority.has_value());
  CHECK_FALSE(parsed.item->scheduled.has_value());
  CHECK(parsed.item->deadline.has_value());
  CHECK_FALSE(parsed.item->created.has_value());
  CHECK(parsed.item->needs.size() == 1);
  CHECK(parsed.item->kind == Kind::todo);
  CHECK(parsed.item->files == std::vector<FilePath>{{.path = "src/"}});
  CHECK(keys(parsed) == std::vector<std::string>{
                            "bad-value A48K7QZ2 priority [#D]",
                            "bad-value A48K7QZ2 SCHEDULED <2026-02-30 Mon>",
                            "bad-value A48K7QZ2 CREATED yesterday",
                            "bad-value A48K7QZ2 KIND idea",
                            "bad-value A48K7QZ2 NEEDS nope",
                            "bad-value A48K7QZ2 FILES /etc/hosts",
                            "bad-value A48K7QZ2 FILES C:/Windows",
                            "bad-value A48K7QZ2 comment Stray.",
                            "bad-value A48K7QZ2 comment *** no date"});
  CHECK(parsed.findings[1].message.starts_with("line 2: "));
  CHECK(parsed.findings[2].message.starts_with("line 5: "));
}

TEST_CASE("A broken date doesn't hide the next one") {
  const ParsedItem parsed = parse_item(
      "* TODO Title\nSCHEDULED: tomorrow DEADLINE: <2027-01-05 Tue>\n"
      ":PROPERTIES:\n:JR_ID: A48K7QZ2\n:END:\n");
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->deadline == Timestamp::parse("<2027-01-05 Tue>"));
  CHECK(keys(parsed) ==
        std::vector<std::string>{"bad-value A48K7QZ2 SCHEDULED tomorrow"});
}

TEST_CASE("One bad field on the planning line leaves the others alone") {
  const auto parse = [](const std::string& planning) {
    return parse_item("* TODO Title\n" + planning +
                      "\n:PROPERTIES:\n:JR_ID: A48K7QZ2\n:END:\n");
  };
  const auto scheduled = Timestamp::parse("<2026-12-22 Tue>");
  const auto deadline = Timestamp::parse("<2027-01-05 Tue>");

  SUBCASE("an empty field counts as absent") {
    const ParsedItem parsed = parse("SCHEDULED: DEADLINE: <2027-01-05 Tue>");
    REQUIRE(parsed.item.has_value());
    CHECK_FALSE(parsed.item->scheduled.has_value());
    CHECK(parsed.item->deadline == deadline);
    CHECK(parsed.findings.empty());
  }
  SUBCASE("a missing closing bracket") {
    const ParsedItem parsed =
        parse("SCHEDULED: <2026-12-22 Tue DEADLINE: <2027-01-05 Tue>");
    REQUIRE(parsed.item.has_value());
    CHECK_FALSE(parsed.item->scheduled.has_value());
    CHECK(parsed.item->deadline == deadline);
    CHECK(keys(parsed) == std::vector<std::string>{
                              "bad-value A48K7QZ2 SCHEDULED <2026-12-22 Tue"});
  }
  SUBCASE("a broken repeat") {
    const ParsedItem parsed = parse("SCHEDULED: <2026-12-22 Tue> SCHEDULED: x");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->scheduled == scheduled);
    CHECK(keys(parsed) ==
          std::vector<std::string>{"bad-value A48K7QZ2 SCHEDULED x"});
  }
  SUBCASE("a readable repeat: the first one counts") {
    const ParsedItem parsed =
        parse("SCHEDULED: <2026-12-22 Tue> SCHEDULED: <2026-12-23 Wed>");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->scheduled == scheduled);
    CHECK(keys(parsed) ==
          std::vector<std::string>{
              "repeated-value A48K7QZ2 SCHEDULED <2026-12-23 Wed>"});
  }
  SUBCASE("a repeat after a broken one") {
    const ParsedItem parsed = parse("SCHEDULED: x SCHEDULED: <2026-12-22 Tue>");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->scheduled == scheduled);
    CHECK(keys(parsed) ==
          std::vector<std::string>{"bad-value A48K7QZ2 SCHEDULED x"});
  }
}

// Org's agenda finds SCHEDULED and DEADLINE only with an active timestamp.
TEST_CASE("The suggested fix for a date has the brackets org expects") {
  const ParsedItem parsed =
      parse_item("* TODO Title\nSCHEDULED: x DEADLINE: x CLOSED: x\n"
                 ":PROPERTIES:\n:JR_ID: A48K7QZ2\n:CREATED: x\n:END:\n");
  REQUIRE(parsed.findings.size() == 4);
  CHECK(parsed.findings[0].fix == "write it like <2026-12-22 Tue>");
  CHECK(parsed.findings[1].fix == "write it like <2026-12-22 Tue>");
  CHECK(parsed.findings[2].fix == "write it like [2026-12-22 Tue 09:00]");
  CHECK(parsed.findings[3].fix == "write it like [2026-12-22 Tue 09:00]");
}

TEST_CASE("Home paths may use a backslash, or be the home folder itself") {
  const Item item = parse_clean(
      item_text("* TODO Title", ":FILES: ~\\.config\\git ~ ~/ ~backup\n"));
  constexpr auto home = FilePath::Kind::home;
  CHECK(item.files ==
        std::vector<FilePath>{{.kind = home, .path = ".config\\git"},
                              {.kind = home, .path = ""},
                              {.kind = home, .path = ""},
                              {.path = "~backup"}});
}

TEST_CASE("Project names with spaces are quoted") {
  const ParsedItem parsed = parse_item(item_text(
      "* TODO Title", ":PROJECT: web \"my proj\" my\"proj \"open end\n"));
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->projects == std::vector<std::string>{"web", "my proj"});
  CHECK(keys(parsed) ==
        std::vector<std::string>{"bad-value A48K7QZ2 PROJECT my\"proj",
                                 "bad-value A48K7QZ2 PROJECT \"open end"});
}

TEST_CASE("Paths with spaces are quoted") {
  const Item item = parse_clean(
      item_text("* TODO Title", ":FILES: src/ \"My Docs/a  b.txt\" "
                                "\"infra:My Docs/\" \"~/My Documents/\" "
                                "\"plain/\"\n"));
  CHECK(item.files == std::vector<FilePath>{{.path = "src/"},
                                            {.path = "My Docs/a  b.txt"},
                                            {.kind = FilePath::Kind::project,
                                             .project = "infra",
                                             .path = "My Docs/"},
                                            {.kind = FilePath::Kind::home,
                                             .path = "My Documents/"},
                                            {.path = "plain/"}});
}

TEST_CASE("Misplaced quotes in :FILES: are reported") {
  const auto check = [](const std::string& files,
                        const std::vector<std::string>& bad) {
    CAPTURE(files);
    const ParsedItem parsed =
        parse_item(item_text("* TODO Title", ":FILES: src/ " + files + "\n"));
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->files == std::vector<FilePath>{{.path = "src/"}});
    std::vector<std::string> expected;
    expected.reserve(bad.size());
    for (const std::string& value : bad) {
      expected.push_back("bad-value A48K7QZ2 FILES " + value);
    }
    CHECK(keys(parsed) == expected);
  };
  check("\"My Docs/ lib/", {"\"My Docs/ lib/"}); // never closed
  check("\"", {"\""});
  check("\"\"", {"\"\""});
  check("\"My Docs/\"lib/", {"\"My Docs/\"lib/"});
  check("infra:\"My Docs/\"", {"infra:\"My", "Docs/\""});
  check("\"/etc/my hosts\"", {"\"/etc/my hosts\""});
}

TEST_CASE("Without a top-level heading or a valid ID there is no item") {
  const auto check = [](std::string_view text, const std::string& key) {
    CAPTURE(text);
    const ParsedItem parsed = parse_item(text);
    CHECK_FALSE(parsed.item.has_value());
    CHECK(keys(parsed) == std::vector<std::string>{key});
  };
  check("", "no-heading");
  check("Just text.\n", "no-heading");
  check("*bold* text\n", "no-heading");
  check("* TODO Title\n", "no-id");
  check("* TODO Title\n:PROPERTIES:\n:JR_ID: nope\n:END:\n", "bad-id");
  check("* TODO Title\n:PROPERTIES:\n:JR_ID: A48K7QZ2\n", "no-id");
  // Org only reads a drawer right below the heading or its planning line.
  check("* TODO Title\nText.\n:PROPERTIES:\n:JR_ID: A48K7QZ2\n:END:\n",
        "no-id");
}
