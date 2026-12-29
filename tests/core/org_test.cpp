#include "core/org.hpp"

#include "doctest/doctest.h"
#include "fixture.hpp"

#include <cstddef>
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
using jumpring::Severity;
using jumpring::Status;
using jumpring::Timestamp;

namespace {

Item parse_clean(std::string_view text) {
  const ParsedItem parsed = parse_item(text);
  CHECK(parsed.findings.empty());
  REQUIRE(parsed.item.has_value());
  return *parsed.item;
}

// A small item with one heading and extra lines in its property drawer.
std::string item_text(const std::string& heading,
                      const std::string& properties = "") {
  return heading + "\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n" + properties +
         ":END:\n";
}

std::string with_crlf(std::string_view text) {
  std::string result;
  for (const char c : text) {
    result += c == '\n' ? "\r\n" : std::string(1, c);
  }
  return result;
}

// Fields of todo_full.org that no Emacs edit in the fixtures changes.
void check_same_as_todo_full(const Item& item) {
  const Item original = parse_clean(read_fixture("todo_full.org"));
  CHECK(item.id == original.id);
  CHECK(item.title == original.title);
  CHECK(item.kind == original.kind);
  CHECK(item.priority == original.priority);
  CHECK(item.scheduled == original.scheduled);
  CHECK(item.deadline == original.deadline);
  CHECK(item.created == original.created);
  CHECK(item.author == original.author);
  CHECK(item.summary == original.summary);
  CHECK(item.needs == original.needs);
  CHECK(item.projects == original.projects);
  CHECK(item.files == original.files);
  CHECK(item.other_properties.empty());
  CHECK(item.logbook.empty());
  REQUIRE(item.comments.size() == original.comments.size());
  for (std::size_t i = 0; i < item.comments.size(); ++i) {
    CHECK(item.comments[i].time == original.comments[i].time);
    CHECK(item.comments[i].author == original.comments[i].author);
  }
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
  CHECK(item.id == Id::parse("A4K7QZ2M"));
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
  CHECK(item.needs[1] == Id::parse("C2P4PP1A"));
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
        "Free-form description. See #C2P4PP1A for the earlier attempt.\n"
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
      parse_clean(item_text("* TODO Title", ":STYLE: habit\n:EMPTY:\n"));
  CHECK(item.other_properties ==
        std::vector<Property>{{"STYLE", "habit"}, {"EMPTY", ""}});
}

// Org itself edits the first copy, but looks up the last one.
TEST_CASE("Of a repeated property the first copy counts; others are reported") {
  const auto parse = [](const std::string& properties) {
    return parse_item(item_text("* TODO Title", properties));
  };

  SUBCASE("a property of jr's own") {
    const ParsedItem parsed = parse(":SUMMARY: First\n:summary: Second\n");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->summary == "First");
    CHECK(parsed.item->other_properties ==
          std::vector<Property>{{"summary", "Second"}});
    REQUIRE(keys(parsed) ==
            std::vector<std::string>{"repeated-value A4K7QZ2M summary Second"});
    CHECK(parsed.findings[0].message.starts_with("line 5: "));
  }
  SUBCASE("an empty first copy") {
    const ParsedItem parsed = parse(":SUMMARY:\n:SUMMARY: Second\n");
    REQUIRE(parsed.item.has_value());
    CHECK_FALSE(parsed.item->summary.has_value());
    CHECK(keys(parsed) ==
          std::vector<std::string>{"repeated-value A4K7QZ2M SUMMARY Second"});
  }
  SUBCASE("an empty second copy: org reads that one") {
    CHECK(keys(parse(":SUMMARY: First\n:SUMMARY:\n")) ==
          std::vector<std::string>{"repeated-value A4K7QZ2M SUMMARY"});
  }
  SUBCASE("a property jr doesn't know") {
    CHECK(keys(parse(":STYLE: habit\n:STYLE: other\n")) ==
          std::vector<std::string>{"repeated-value A4K7QZ2M STYLE other"});
  }
  SUBCASE("the ID") {
    const ParsedItem parsed = parse(":JR_ID: B7QM2D9X\n");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->id == Id::parse("A4K7QZ2M"));
    CHECK(keys(parsed) ==
          std::vector<std::string>{"repeated-value A4K7QZ2M JR_ID B7QM2D9X"});
  }
  SUBCASE("lines that org adds together may repeat") {
    CHECK(parse(":STYLE: a\n:STYLE+: b\n:STYLE+: c\n").findings.empty());
  }
}

// Org adds the value of :NEEDS+: to that of :NEEDS:, wherever it is.
TEST_CASE("Values added to jr's own properties with + are reported") {
  const auto parse = [](const std::string& properties) {
    return parse_item(item_text("* TODO Title", properties));
  };

  SUBCASE("they stay as other properties, and aren't used") {
    const ParsedItem parsed = parse(":NEEDS: B7QM2D9X\n:NEEDS+: C2P4PP1A\n");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->needs.size() == 1);
    CHECK(parsed.item->other_properties ==
          std::vector<Property>{{"NEEDS+", "C2P4PP1A"}});
    REQUIRE(keys(parsed) ==
            std::vector<std::string>{"bad-value A4K7QZ2M NEEDS+ C2P4PP1A"});
    CHECK(parsed.findings[0].severity == Severity::error);
    CHECK(parsed.findings[0].message.starts_with("line 5: "));
    CHECK(parsed.findings[0].fix ==
          "move the value to :NEEDS: or remove the line");
  }
  SUBCASE("without the property itself, in either case") {
    CHECK(keys(parse(":needs+: C2P4PP1A\n")) ==
          std::vector<std::string>{"bad-value A4K7QZ2M needs+ C2P4PP1A"});
  }
  SUBCASE("each line, for any property of jr's own") {
    CHECK(keys(parse(":FILES+: src/\n:PROJECT+: a\n:PROJECT+: b\n")) ==
          std::vector<std::string>{"bad-value A4K7QZ2M FILES+ src/",
                                   "bad-value A4K7QZ2M PROJECT+ a",
                                   "bad-value A4K7QZ2M PROJECT+ b"});
  }
  SUBCASE("an empty one adds nothing") {
    CHECK(parse(":NEEDS: B7QM2D9X\n:NEEDS+:\n").findings.empty());
  }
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

TEST_CASE("Emacs: tags, and DONE with a CLOSED time") {
  const Item item = parse_clean(read_fixture("emacs_done.org"));
  check_same_as_todo_full(item);
  CHECK(item.status == Status::done);
  CHECK(item.closed == Timestamp::parse("[2026-12-21 Mon 11:15]"));
  CHECK(item.tags == std::vector<std::string>{"auth", "@work"});
}

TEST_CASE("Emacs: indented text and realigned properties") {
  const Item item = parse_clean(read_fixture("emacs_indented.org"));
  check_same_as_todo_full(item);
  CHECK(item.description ==
        "  Free-form description. See #C2P4PP1A for the earlier attempt.\n"
        "\n"
        "** Plan\n"
        "   - [ ] the user's own subheadings are part of the description\n"
        "\n");
  CHECK(item.comments[1].body == "    No author on this one.\n");
}

TEST_CASE("Emacs: Windows line endings are kept in raw text only") {
  const Item item = parse_clean(read_fixture("emacs_crlf.org"));
  const Item original = parse_clean(read_fixture("todo_full.org"));
  check_same_as_todo_full(item);
  CHECK(item.description == with_crlf(original.description));
  CHECK(item.comments[0].body == with_crlf(original.comments[0].body));
}

TEST_CASE("Emacs: a repeating item's log isn't part of the description") {
  // One logs into a drawer, the other right below the properties.
  for (const std::string name : {"emacs_logbook.org", "emacs_repeat.org"}) {
    CAPTURE(name);
    const Item item = parse_clean(read_fixture(name));
    CHECK(item.status == Status::todo);
    CHECK(item.scheduled == Timestamp::parse("<2027-01-04 Mon +1w>"));
    CHECK(item.last_repeat == Timestamp::parse("[2026-12-28 Mon 09:05]"));
    CHECK(
        item.logbook ==
        "- State \"DONE\"       from \"TODO\"       [2026-12-28 Mon 09:05]\n"
        "- State \"DONE\"       from \"TODO\"       [2026-12-21 Mon 08:30]\n");
    CHECK(item.description == "- Two litres.\n");
  }
}

TEST_CASE("Emacs: a note above the state changes, after a blank line") {
  const Item item = parse_clean(read_fixture("emacs_note.org"));
  CHECK(item.logbook ==
        "- Note taken on [2026-12-22 Tue 12:00] \\\\\n"
        "  Went to the corner shop.\n"
        "\n"
        "  It was open.\n"
        "- State \"DONE\"       from \"TODO\"       [2026-12-21 Mon 08:30]\n");
  CHECK(item.description == "  Two litres.\n");
}

TEST_CASE("Every kind of log entry org writes by default is read") {
  const std::string time = "[2026-12-21 Mon 08:30]";
  for (const std::string entry :
       {"State \"DONE\"       from              ",
        "State              from \"TODO\"       ", "CLOSING NOTE ",
        "Note taken on ", "Rescheduled from \"[2026-12-20 Sun]\" on ",
        "Not scheduled, was \"[2026-12-20 Sun]\" on ",
        "New deadline from \"[2026-12-20 Sun]\" on ",
        "Removed deadline, was \"[2026-12-20 Sun]\" on ", "Refiled on "}) {
    CAPTURE(entry);
    std::string line = "- ";
    line.append(entry).append(time).append("\n");
    // Without the two backslashes no note follows, even if text is indented.
    const Item item =
        parse_clean(item_text("* TODO Title") + line + "  Description.\n");
    CHECK(item.logbook == line);
    CHECK(item.description == "  Description.\n");
  }
}

TEST_CASE("A blank line before the log belongs to neither part") {
  const std::string entry = "- Note taken on [2026-12-21 Mon 08:30]\n";
  const Item item =
      parse_clean(item_text("* TODO Title") + "\n:LOGBOOK:\n" + entry +
                  ":END:\n\n" + entry + "\nDescription.\n");
  CHECK(item.logbook == entry + entry);
  CHECK(item.description == "\nDescription.\n");
}

TEST_CASE("Log entries in the first drawer come before those above it") {
  const auto entry = [](const std::string& day) {
    return "- Note taken on [2026-12-" + day + " 08:30]\n";
  };
  const auto drawer = [](const std::string& entries) {
    return ":LOGBOOK:\n" + entries + ":END:\n";
  };
  const std::string a = entry("21 Mon");
  const std::string b = entry("22 Tue");
  const std::string c = entry("23 Wed");
  // `line` is the drawer's, counted from the first one below the properties.
  const auto check = [](const std::string& log, const std::string& logbook,
                        std::optional<std::size_t> line) {
    CAPTURE(log);
    const ParsedItem parsed =
        parse_item(item_text("* TODO Title") + log + "Description.\n");
    CHECK(parsed.findings.empty());
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->logbook == logbook);
    CHECK(parsed.item->description == "Description.\n");
    CHECK(parsed.log_drawer == (line ? std::optional(*line + 4) : line));
  };
  check("", "", std::nullopt);
  check(a + b, a + b, std::nullopt);
  check(drawer(""), "", 0);
  check(drawer(a) + b, a + b, 0);
  check(a + drawer(b), b + a, 1);
  check(a + "\n" + drawer(b) + c, b + a + c, 2);
  // Only the first drawer moves up.
  check(a + drawer(b) + drawer(c), b + a + c, 1);
  check(a + drawer("") + drawer(b), a + b, 1);
}

TEST_CASE("A note ends where org's list item does") {
  const std::string entry = "  - Note taken on [2026-12-21 Mon 08:30] \\\\\n";
  const auto check = [&](const std::string& note, const std::string& rest) {
    CAPTURE(note);
    const Item item =
        parse_clean(item_text("* TODO Title") + entry + note + rest);
    CHECK(item.logbook == entry + note);
    CHECK(item.description == rest);
  };
  check("\tA tab reaches column 8.\n", "  Description.\n");
  check("    Note.\n", "\n\n    Two blank lines end it.\n");
}

TEST_CASE("A note on a state change belongs to the log") {
  const std::string entry = "- State \"DONE\"       from \"TODO\"       "
                            "[2026-12-21 Mon 08:30] \\\\\n"
                            "  Went to the corner shop.\n"
                            "\n"
                            "  It was open.\n";
  const Item item =
      parse_clean(item_text("* TODO Title") + entry + "\nDescription.\n");
  CHECK(item.logbook == entry);
  CHECK(item.description == "\nDescription.\n");
}

TEST_CASE("Text that only looks like a log is part of the description") {
  for (const std::string text :
       {"- State of play\n", "- State \"DONE\" is final\n",
        "- State \"ready\" comes from the server\n",
        "- Note taken on [2026-12-21 Mon 08:30] by me\n",
        "Text.\n- State \"DONE\" from \"TODO\" [2026-12-21 Mon 08:30]\n"}) {
    const Item item = parse_clean(item_text("* TODO Title") + text);
    CHECK(item.logbook.empty());
    CHECK(item.description == text);
  }
}

TEST_CASE("A logbook without :END: is description, and reported") {
  const std::string log = "- Note taken on [2026-12-21 Mon 08:30]\n";
  for (const std::string& text :
       {":LOGBOOK:\n" + log, ":LOGBOOK:\n** Plan\n:END:\n" + log}) {
    CAPTURE(text);
    const ParsedItem parsed = parse_item(item_text("* TODO Title") + text);
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->logbook.empty());
    CHECK(parsed.item->description == text);
    REQUIRE(keys(parsed) == std::vector<std::string>{"open-logbook A4K7QZ2M"});
    CHECK(parsed.findings[0].message.starts_with("line 5: "));
  }
  SUBCASE("log entries above it still count") {
    const ParsedItem parsed =
        parse_item(item_text("* TODO Title") + log + ":LOGBOOK:\n" + log);
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->logbook == log);
    CHECK(keys(parsed) == std::vector<std::string>{"open-logbook A4K7QZ2M"});
  }
  SUBCASE("further down, it's only text") {
    parse_clean(item_text("* TODO Title") + "Text.\n:LOGBOOK:\n" + log);
  }
}

TEST_CASE("Tags are split from the title as org does") {
  const auto check = [](const std::string& heading, const std::string& title,
                        const std::vector<std::string>& tags) {
    CAPTURE(heading);
    const Item item = parse_clean(item_text(heading));
    CHECK(item.title == title);
    CHECK(item.tags == tags);
  };
  check("* TODO Title :a:b_1:  ", "Title", {"a", "b_1"});
  check("* TODO Title\t:@home:#x:50%:", "Title", {"@home", "#x", "50%"});
  check("* TODO Title :größe:", "Title", {"größe"});
  check("* TODO [#A] :a:", "", {"a"});
  check("* TODO Title:a:", "Title:a:", {});
  check("* TODO Title :a b:", "Title :a b:", {});
  check("* TODO Title :a-b:", "Title :a-b:", {});
  check("* TODO Title :a: more", "Title :a: more", {});
}

TEST_CASE("Values that can't be read are reported and left out") {
  const ParsedItem parsed =
      parse_item("* TODO [#D] Title\n"
                 "SCHEDULED: <2026-02-30 Mon> DEADLINE: <2027-01-05 Tue>\n"
                 ":PROPERTIES:\n:JR_ID: A4K7QZ2M\n:CREATED: yesterday\n"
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
                            "bad-value A4K7QZ2M priority [#D]",
                            "bad-value A4K7QZ2M SCHEDULED <2026-02-30 Mon>",
                            "bad-value A4K7QZ2M CREATED yesterday",
                            "bad-value A4K7QZ2M KIND idea",
                            "bad-value A4K7QZ2M NEEDS nope",
                            "bad-value A4K7QZ2M FILES /etc/hosts",
                            "bad-value A4K7QZ2M FILES C:/Windows",
                            "bad-value A4K7QZ2M comment Stray.",
                            "bad-value A4K7QZ2M comment *** no date"});
  CHECK(parsed.findings[1].message.starts_with("line 2: "));
  CHECK(parsed.findings[2].message.starts_with("line 5: "));
}

TEST_CASE("A broken date doesn't hide the next one") {
  const ParsedItem parsed = parse_item(
      "* TODO Title\nSCHEDULED: tomorrow DEADLINE: <2027-01-05 Tue>\n"
      ":PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n");
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->deadline == Timestamp::parse("<2027-01-05 Tue>"));
  CHECK(keys(parsed) ==
        std::vector<std::string>{"bad-value A4K7QZ2M SCHEDULED tomorrow"});
}

TEST_CASE("One bad field on the planning line leaves the others alone") {
  const auto parse = [](const std::string& planning) {
    return parse_item("* TODO Title\n" + planning +
                      "\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n");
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
                              "bad-value A4K7QZ2M SCHEDULED <2026-12-22 Tue"});
  }
  SUBCASE("a broken repeat") {
    const ParsedItem parsed = parse("SCHEDULED: <2026-12-22 Tue> SCHEDULED: x");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->scheduled == scheduled);
    CHECK(keys(parsed) ==
          std::vector<std::string>{"bad-value A4K7QZ2M SCHEDULED x"});
  }
  SUBCASE("a readable repeat: the first one counts") {
    const ParsedItem parsed =
        parse("SCHEDULED: <2026-12-22 Tue> SCHEDULED: <2026-12-23 Wed>");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->scheduled == scheduled);
    CHECK(keys(parsed) ==
          std::vector<std::string>{
              "repeated-value A4K7QZ2M SCHEDULED <2026-12-23 Wed>"});
  }
  SUBCASE("several words instead of a date") {
    const ParsedItem parsed =
        parse("SCHEDULED: next week DEADLINE: <2027-01-05 Tue>");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->deadline == deadline);
    CHECK(keys(parsed) ==
          std::vector<std::string>{"bad-value A4K7QZ2M SCHEDULED next week"});
  }
  SUBCASE("text after a date") {
    const ParsedItem parsed = parse("SCHEDULED: <2026-12-22 Tue> call Bob");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->scheduled == scheduled);
    CHECK(keys(parsed) ==
          std::vector<std::string>{"extra-text A4K7QZ2M call Bob"});
  }
  SUBCASE("text in a date") {
    for (const std::string words : {"ask Bob", "Tue ask", "Tue 3"}) {
      CAPTURE(words);
      const ParsedItem parsed = parse("SCHEDULED: <2026-12-22 " + words + ">");
      REQUIRE(parsed.item.has_value());
      CHECK(parsed.item->scheduled == scheduled);
      const std::string extra =
          words.starts_with("Tue ") ? words.substr(4) : words;
      CHECK(keys(parsed) ==
            std::vector<std::string>{"extra-text A4K7QZ2M " + extra});
    }
    // These can be weekdays in another language.
    CHECK(keys(parse("SCHEDULED: <2026-12-22 mar.>")).empty());
    CHECK(keys(parse("SCHEDULED: <2026-12-22 Th 3>")).empty());
  }
  SUBCASE("a date range: the start counts") {
    const ParsedItem parsed =
        parse("SCHEDULED: <2026-12-22 Tue>--<2026-12-23 Wed>");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->scheduled == scheduled);
    CHECK(keys(parsed) ==
          std::vector<std::string>{"extra-text A4K7QZ2M --<2026-12-23 Wed>"});
  }
  SUBCASE("a repeat after a broken one") {
    const ParsedItem parsed = parse("SCHEDULED: x SCHEDULED: <2026-12-22 Tue>");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->scheduled == scheduled);
    CHECK(keys(parsed) ==
          std::vector<std::string>{"bad-value A4K7QZ2M SCHEDULED x"});
  }
}

// Org's agenda finds SCHEDULED and DEADLINE only in <...>, CLOSED only in
// [...].
TEST_CASE("A date in the wrong brackets is read and reported") {
  const ParsedItem parsed =
      parse_item("* DONE Title\nCLOSED: <2026-12-21 Mon 11:15> SCHEDULED: "
                 "[2026-12-22 Tue] DEADLINE: [2027-01-05 Tue]\n"
                 ":PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n");
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->scheduled == Timestamp::parse("[2026-12-22 Tue]"));
  CHECK(parsed.item->deadline == Timestamp::parse("[2027-01-05 Tue]"));
  CHECK(parsed.item->closed == Timestamp::parse("<2026-12-21 Mon 11:15>"));
  REQUIRE(keys(parsed) ==
          std::vector<std::string>{
              "wrong-brackets A4K7QZ2M CLOSED <2026-12-21 Mon 11:15>",
              "wrong-brackets A4K7QZ2M SCHEDULED [2026-12-22 Tue]",
              "wrong-brackets A4K7QZ2M DEADLINE [2027-01-05 Tue]"});
  CHECK(parsed.findings[0].fix == "write it like [2026-12-22 Tue 09:00]");
  CHECK(parsed.findings[1].fix == "write it like <2026-12-22 Tue>");
}

TEST_CASE("The suggested fix for a date has the brackets org expects") {
  const ParsedItem parsed =
      parse_item("* TODO Title\nSCHEDULED: x DEADLINE: x CLOSED: x\n"
                 ":PROPERTIES:\n:JR_ID: A4K7QZ2M\n:CREATED: x\n:END:\n");
  REQUIRE(parsed.findings.size() == 4);
  CHECK(parsed.findings[0].fix == "write it like <2026-12-22 Tue>, or remove "
                                  "every SCHEDULED: jr edit A4K7QZ2M --sched "
                                  "none");
  CHECK(parsed.findings[1].fix == "write it like <2026-12-22 Tue>, or remove "
                                  "every DEADLINE: jr edit A4K7QZ2M --due "
                                  "none");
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
        std::vector<std::string>{"bad-value A4K7QZ2M PROJECT my\"proj",
                                 "bad-value A4K7QZ2M PROJECT \"open end"});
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
      expected.push_back("bad-value A4K7QZ2M FILES " + value);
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

TEST_CASE("Without a top-level heading or the file's ID there is no item") {
  const std::optional<Id> file_id = Id::parse("C2P4PP1A");
  REQUIRE(file_id.has_value());
  const auto check = [&](std::string_view text, const std::string& code) {
    CAPTURE(text);
    const ParsedItem parsed = parse_item(text, *file_id);
    CHECK_FALSE(parsed.item.has_value());
    CHECK(keys(parsed) == std::vector<std::string>{code + " C2P4PP1A"});
    REQUIRE(parsed.findings.size() == 1);
    CHECK(parsed.findings[0].item == file_id);
  };
  check("", "no-heading");
  check("Just text.\n", "no-heading");
  check("*bold* text\n", "no-heading");
  check("* TODO Title\n", "no-id");
  check("* TODO Title\n:PROPERTIES:\n:JR_ID: nope\n:END:\n", "bad-id");
  check("** TODO Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n", "no-heading");
  // Org only reads a drawer right below the heading or its planning line.
  check("* TODO Title\nText.\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n",
        "no-id");
  // Nothing else is reported: the rest is probably about the other item.
  check("* TODO [#D] Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n",
        "wrong-id");
}

TEST_CASE("The ID in the file may be in lower case") {
  const std::optional<Id> file_id = Id::parse("A4K7QZ2M");
  REQUIRE(file_id.has_value());
  const ParsedItem parsed = parse_item(
      "* TODO Title\n:PROPERTIES:\n:JR_ID: a4k7qz2m\n:END:\n", *file_id);
  CHECK(parsed.findings.empty());
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->id == *file_id);
}

// merged_status.org is what `git merge-file --union` makes of todo_full.org
// when one side marks it DONE and the other DROPPED.
TEST_CASE("Union merge: of two status headings, the first one counts") {
  const ParsedItem parsed = parse_item(read_fixture("merged_status.org"));
  REQUIRE(parsed.item.has_value());
  check_same_as_todo_full(*parsed.item);
  CHECK(parsed.item->status == Status::done);
  CHECK(parsed.item->closed == Timestamp::parse("[2026-12-21 Mon 11:15]"));
  REQUIRE(
      keys(parsed) ==
      std::vector<std::string>{
          "second-heading A4K7QZ2M * DROPPED [#B] Save the auth conversation",
          "second-planning A4K7QZ2M CLOSED: [2026-12-21 Mon 14:30] "
          "SCHEDULED: <2026-12-22 Tue> DEADLINE: <2027-01-05 Tue>"});
  // Both headings are named, so it's clear what to choose between.
  CHECK(parsed.findings[0].message.starts_with("line 4: "));
  CHECK(parsed.findings[0].message.find("line 2") != std::string::npos);
}

TEST_CASE("Union merge: a second planning line adds what the first lacks") {
  const ParsedItem parsed =
      parse_item("* TODO Title\nSCHEDULED: <2026-12-22 Tue>\n"
                 "SCHEDULED: <2026-12-23 Wed> DEADLINE: <2027-01-05 Tue>\n"
                 ":PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n");
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->scheduled == Timestamp::parse("<2026-12-22 Tue>"));
  CHECK(parsed.item->deadline == Timestamp::parse("<2027-01-05 Tue>"));
  CHECK(keys(parsed) ==
        std::vector<std::string>{
            "second-planning A4K7QZ2M SCHEDULED: <2026-12-23 Wed> "
            "DEADLINE: <2027-01-05 Tue>"});
}

TEST_CASE("Union merge: two headings may share one planning line") {
  const ParsedItem parsed =
      parse_item("* TODO One\n* TODO Two\nSCHEDULED: <2026-12-22 Tue>\n"
                 ":PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n");
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->title == "One");
  CHECK(parsed.item->scheduled == Timestamp::parse("<2026-12-22 Tue>"));
  CHECK(keys(parsed) ==
        std::vector<std::string>{"second-heading A4K7QZ2M * TODO Two"});
}

TEST_CASE("Union merge: an open TODO doesn't get the other side's CLOSED") {
  const std::string rest =
      "* DONE Old\nCLOSED: [2026-12-21 Mon 11:15] "
      "SCHEDULED: <2026-12-22 Tue>\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n";
  for (const std::string first :
       {"* TODO New\n", "* TODO New\nDEADLINE: <2027-01-05 Tue>\n"}) {
    CAPTURE(first);
    const ParsedItem parsed = parse_item(first + rest);
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->status == Status::todo);
    CHECK_FALSE(parsed.item->closed.has_value());
    CHECK(parsed.item->scheduled == Timestamp::parse("<2026-12-22 Tue>"));
  }
}

TEST_CASE("A top-level heading in the description is kept and reported") {
  const std::string text = "Before.\n* Plan\nAfter.\n";
  const ParsedItem parsed = parse_item(item_text("* TODO Title") + text);
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->description == text);
  REQUIRE(keys(parsed) ==
          std::vector<std::string>{"second-heading A4K7QZ2M * Plan"});
  CHECK(parsed.findings[0].message.starts_with("line 6: "));
}

TEST_CASE("A comment with two stars is still a comment") {
  const ParsedItem parsed = parse_item(
      item_text("* TODO Title") + "** Comments\n"
                                  "** [2026-12-20 Sun 09:12] claude\nOne.\n"
                                  "*** [2026-12-21 Mon 10:00]\nTwo.\n");
  REQUIRE(parsed.item.has_value());
  CHECK(parsed.item->description.empty());
  REQUIRE(parsed.item->comments.size() == 2);
  CHECK(parsed.item->comments[0].author == "claude");
  CHECK(parsed.item->comments[0].body == "One.\n");
  CHECK(keys(parsed) ==
        std::vector<std::string>{
            "wrong-level A4K7QZ2M ** [2026-12-20 Sun 09:12] claude"});
}

TEST_CASE("A broken property drawer is read as far as possible") {
  const std::string start = "* TODO Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n";
  const std::string log = "- Note taken on [2026-12-21 Mon 08:30]\n";

  SUBCASE("a line that isn't a property is skipped") {
    const ParsedItem parsed =
        parse_item(start + "Stray.\n:AUTHOR: alice\n:END:\nText.\n");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->author == "alice");
    CHECK(parsed.item->description == "Text.\n");
    REQUIRE(keys(parsed) ==
            std::vector<std::string>{"bad-drawer-line A4K7QZ2M Stray."});
    CHECK(parsed.findings[0].message.starts_with("line 4: "));
  }
  SUBCASE("without :END: it stops at the first other line") {
    const ParsedItem parsed =
        parse_item(start + ":AUTHOR: alice\nText.\n** Plan\n:END:\n");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->author == "alice");
    CHECK(parsed.item->description == "Text.\n** Plan\n:END:\n");
    CHECK(keys(parsed) == std::vector<std::string>{"open-drawer A4K7QZ2M"});
  }
  SUBCASE("an indented bullet is a stray line, not a heading") {
    const ParsedItem parsed =
        parse_item(start + "  * bullet\n:AUTHOR: alice\n:END:\nText.\n");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->author == "alice");
    CHECK(parsed.item->description == "Text.\n");
    CHECK(keys(parsed) ==
          std::vector<std::string>{"bad-drawer-line A4K7QZ2M * bullet"});
  }
  SUBCASE("a later drawer's :END: isn't taken for the missing one") {
    const std::string body = "Text.\n:NOTES:\nMore.\n:END:\n";
    const ParsedItem parsed = parse_item(start + body);
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->description == body);
    CHECK(keys(parsed) == std::vector<std::string>{"open-drawer A4K7QZ2M"});
  }
  SUBCASE("without :END: at the end of the file") {
    const ParsedItem parsed = parse_item(start);
    REQUIRE(parsed.item.has_value());
    CHECK(keys(parsed) == std::vector<std::string>{"open-drawer A4K7QZ2M"});
  }
  SUBCASE("the logbook's :END: isn't taken for the missing one") {
    const ParsedItem parsed =
        parse_item(start + ":LOGBOOK:\n" + log + ":END:\nText.\n");
    REQUIRE(parsed.item.has_value());
    CHECK(parsed.item->logbook == log);
    CHECK(parsed.item->description == "Text.\n");
    CHECK(keys(parsed) == std::vector<std::string>{"open-drawer A4K7QZ2M"});
  }
}

TEST_CASE("Without a top-level heading, a deeper one is pointed out") {
  const ParsedItem parsed =
      parse_item("\n** TODO Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n");
  REQUIRE(parsed.findings.size() == 1);
  CHECK(parsed.findings[0].message.starts_with("line 2: "));
}

// jr refuses a write that adds an error; it only shows warnings.
TEST_CASE("What can't be read is an error, what can is a warning") {
  const auto check = [](const std::string& text, const std::string& code,
                        Severity severity) {
    CAPTURE(text);
    const ParsedItem parsed = parse_item(text);
    REQUIRE(parsed.findings.size() == 1);
    CHECK(parsed.findings[0].key.starts_with(code));
    CHECK(parsed.findings[0].severity == severity);
  };
  const std::string drawer = ":PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n";
  const std::string item = "* TODO Title\n" + drawer;

  check("Text.\n", "no-heading", Severity::error);
  check("* TODO Title\n", "no-id", Severity::error);
  check("* TODO Title\n:PROPERTIES:\n:JR_ID: x\n:END:\n", "bad-id",
        Severity::error);
  check("* TODO Title\nDEADLINE: <soon>\n" + drawer, "bad-value",
        Severity::error);
  check(item_text("* TODO Title", ":NEEDS: x\n"), "bad-value", Severity::error);

  check("* TODO Title\nDEADLINE: <2026-12-22 Tue> 9am\n" + drawer, "extra-text",
        Severity::warning);
  check("* TODO Title\nDEADLINE: [2026-12-22 Tue]\n" + drawer, "wrong-brackets",
        Severity::warning);
  check("* TODO Title\nDEADLINE: <2026-12-22 Tue>\n"
        "SCHEDULED: <2026-12-21 Mon>\n" +
            drawer,
        "second-planning", Severity::warning);
  check(item_text("* TODO Title", ":SUMMARY: a\n:SUMMARY: b\n"),
        "repeated-value", Severity::warning);
  check(item_text("* TODO Title", "Stray.\n"), "bad-drawer-line",
        Severity::warning);
  check("* TODO Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n", "open-drawer",
        Severity::warning);
  check(item + ":LOGBOOK:\n", "open-logbook", Severity::warning);
  check(item + "* TODO Other\n", "second-heading", Severity::warning);
  check(item + "** Comments\n** [2026-12-20 Sun 09:12]\nText.\n", "wrong-level",
        Severity::warning);
}
