#include "core/org.hpp"

#include "doctest/doctest.h"
#include "fixture.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using jumpring::Clear;
using jumpring::FilePath;
using jumpring::Id;
using jumpring::Item;
using jumpring::Kind;
using jumpring::parse_item;
using jumpring::Status;
using jumpring::Timestamp;
using jumpring::update_item;
using jumpring::UpdateNotes;

namespace {

Item parse(const std::string& text) {
  CAPTURE(text);
  std::optional<Item> item = parse_item(text).item;
  REQUIRE(item.has_value());
  return *item;
}

Id id(std::string_view text) {
  const std::optional<Id> result = Id::parse(text);
  REQUIRE(result.has_value());
  return *result;
}

using Change = std::function<void(Item&)>;

// `text` after `change`. Also checks that it reads back as the changed item.
std::string update(const std::string& text, const Change& change) {
  Item item = parse(text);
  change(item);
  const std::optional<std::string> result = update_item(text, item);
  REQUIRE(result.has_value());
  CAPTURE(*result);
  CHECK(parse(*result) == item);
  return *result;
}

// `text` with its only `from` replaced.
std::string replace(std::string text, std::string_view from,
                    std::string_view to) {
  const std::size_t at = text.find(from);
  REQUIRE(at != text.npos);
  REQUIRE(text.find(from, at + 1) == text.npos);
  return text.replace(at, from.size(), to);
}

std::vector<std::string> fixture_names() {
  std::vector<std::string> names;
  for (const auto& entry :
       std::filesystem::directory_iterator("tests/fixtures")) {
    if (entry.path().extension() == ".org") {
      names.push_back(entry.path().filename().string());
    }
  }
  REQUIRE(!names.empty());
  return names;
}

// A file with these lines between the heading's line and the description.
std::string file(const std::string& heading, const std::string& planning,
                 const std::string& properties) {
  return heading + '\n' + planning + ":PROPERTIES:\n:JR_ID:    A4K7QZ2M\n" +
         properties + ":END:\nText.\n";
}

Timestamp time(std::string_view text) {
  const std::optional<Timestamp> result = Timestamp::parse(text);
  REQUIRE(result.has_value());
  return *result;
}

Change add_comment(const std::string& body) {
  return [=](Item& item) {
    item.comments.push_back(
        {.time = time("[2026-12-22 Tue 09:00]"), .body = body});
  };
}

// A std::string because C++20 can't join a string_view to a string with +.
// NOLINTNEXTLINE(modernize-use-string-view)
std::string log_entry() {
  return "- State \"DONE\"       from \"TODO\"       [2026-12-22 Tue 09:00]\n";
}

Change add_log(const std::string& entries) {
  return [=](Item& item) { item.logbook.insert(0, entries); };
}

} // namespace

TEST_CASE("Any fixture is written back byte for byte when nothing changed") {
  for (const std::string& name : fixture_names()) {
    CAPTURE(name);
    const std::string text = read_fixture(name);
    CHECK(update(text, [](Item&) {}) == text);
  }
}

TEST_CASE("One changed field changes one line, in any fixture") {
  const std::optional<Timestamp> time =
      Timestamp::parse("[2026-12-24 Thu 10:00]");
  const std::optional<Timestamp> date = Timestamp::parse("<2026-12-24 Thu>");
  const std::vector<Change> changes{
      [](Item& item) { item.title = "New title"; },
      [](Item& item) { item.priority = 1; },
      [&](Item& item) { item.scheduled = date; },
      [&](Item& item) { item.deadline = date; },
      [&](Item& item) { item.created = time; },
      [&](Item& item) { item.last_repeat = time; },
      [](Item& item) { item.author = "bob"; },
      [](Item& item) { item.summary = "New summary"; },
      [](Item& item) { item.needs.push_back(id("D4N5F6G7")); },
      [](Item& item) { item.projects.emplace_back("my proj"); },
      [](Item& item) { item.files.push_back({.path = "docs/"}); }};
  const auto count_lines = [](const std::string& text) {
    return std::ranges::count(text, '\n');
  };
  for (const std::string& name : fixture_names()) {
    CAPTURE(name);
    const std::string before = read_fixture(name);
    for (std::size_t i = 0; i < changes.size(); ++i) {
      CAPTURE(i);
      const std::string after = update(before, changes[i]);
      // What's the same at the start and end leaves out only one line.
      const auto from_start = std::ranges::mismatch(before, after).in1;
      const auto from_end = std::ranges::mismatch(before | std::views::reverse,
                                                  after | std::views::reverse)
                                .in1.base();
      CHECK(after != before);
      CHECK((from_end <= from_start ||
             std::count(from_start, from_end, '\n') == 0));
      const auto added = count_lines(after) - count_lines(before);
      CHECK((added == 0 || added == 1));
    }
  }
}

TEST_CASE("Marking an item done changes the heading and planning line") {
  const Change done = [](Item& item) {
    item.status = Status::done;
    item.closed = Timestamp::parse("[2026-12-21 Mon 11:15]");
  };
  const std::string planned = read_fixture("todo_full.org");
  CHECK(update(planned, done) ==
        replace(replace(planned, "* TODO", "* DONE"), "<2027-01-05 Tue>",
                "<2027-01-05 Tue> CLOSED: [2026-12-21 Mon 11:15]"));
  const std::string minimal = read_fixture("todo_minimal.org");
  CHECK(update(minimal, done) ==
        replace(minimal, "* TODO Buy milk\n",
                "* DONE Buy milk\nCLOSED: [2026-12-21 Mon 11:15]\n"));
}

TEST_CASE("Reopening keeps the rest of the planning line, and the tags") {
  const std::string text = read_fixture("emacs_done.org");
  const Change reopen = [](Item& item) {
    item.status = Status::todo;
    item.closed.reset();
  };
  CHECK(update(text, reopen) == replace(replace(text, "* DONE", "* TODO"),
                                        "CLOSED: [2026-12-21 Mon 11:15] ", ""));
  // Nothing else on the line: the line goes too.
  CHECK(update(file("* DONE Title", "CLOSED: [2026-12-21 Mon 11:15]\n", ""),
               reopen) == file("* TODO Title", "", ""));
}

TEST_CASE("Text after a line's last date moves to the description") {
  const auto unplan = [](const std::string& text) {
    Item item = parse(text);
    item.scheduled.reset();
    item.deadline.reset();
    return update_item(text, item);
  };
  CHECK(unplan(
            file("* TODO Title", "DEADLINE: <2026-12-25 Fri> ask Bob\n", "")) ==
        replace(file("* TODO Title", "", ""), "Text.\n", "ask Bob\nText.\n"));
  // From two dates, and from a second line.
  CHECK(unplan(file("* TODO Title",
                    "SCHEDULED: <2026-12-22 Tue> one DEADLINE: "
                    "<2026-12-25 Fri> two\nDEADLINE: <2026-12-26 Sat> three\n",
                    "")) == replace(file("* TODO Title", "", ""), "Text.\n",
                                    "one two\nthree\nText.\n"));
  // The star alone would make it a heading.
  CHECK(unplan(file("* TODO Title", "DEADLINE: <2026-12-25 Fri> * Bob\n",
                    "")) == replace(file("* TODO Title", "", ""), "Text.\n",
                                    "After the date: * Bob\nText.\n"));
  // Below the log, with the file's line endings.
  const std::string rest = ":PROPERTIES:\r\n:JR_ID: A4K7QZ2M\r\n:END:\r\n"
                           ":LOGBOOK:\r\n- Note taken on [2026-12-20 Sun "
                           "09:12]\r\n:END:\r\n";
  CHECK(unplan("* TODO Title\r\nDEADLINE: <2026-12-25 Fri> ask Bob\r\n" + rest +
               "** Comments\r\n") ==
        "* TODO Title\r\n" + rest + "ask Bob\r\n** Comments\r\n");
}

TEST_CASE("The parts of a heading change on their own") {
  const auto heading = [](const std::string& line, const Change& change) {
    const std::string text = update(file(line, "", ""), change);
    return text.substr(0, text.find('\n'));
  };
  const Change drop_priority = [](Item& item) { item.priority.reset(); };
  const Change retitle = [](Item& item) { item.title = "New"; };
  CHECK(heading("* TODO [#B] Title   :a:", drop_priority) ==
        "* TODO Title   :a:");
  CHECK(heading("* TODO [#B] Title   :a:", retitle) == "* TODO [#B] New   :a:");
  CHECK(heading("* Title", retitle) == "* New");
  CHECK(heading("* :a:", retitle) == "* New :a:");
  // A priority jr can't use stays until it's replaced.
  CHECK(heading("* TODO [#D] Title", retitle) == "* TODO [#D] New");
  CHECK(heading("* TODO [#D] Title", [](Item& item) { item.priority = 3; }) ==
        "* TODO [#C] Title");
}

TEST_CASE("A changed heading without tags has no blanks at the end") {
  const Change change = [](Item& item) { item.title = "New"; };
  for (const std::string newline : {"\n", "\r\n"}) {
    const std::string drawer = newline + ":PROPERTIES:" + newline +
                               ":JR_ID:    A4K7QZ2M" + newline +
                               ":END:" + newline;
    CHECK(update("* TODO " + drawer, change) == "* TODO New" + drawer);
    CHECK(update("* TODO Old \t" + drawer, change) == "* TODO New" + drawer);
    CHECK(update("* TODO Old   :a:" + drawer, change) ==
          "* TODO New   :a:" + drawer);
  }
}

TEST_CASE("A heading that loses its only word is still a heading") {
  const Change make_note = [](Item& item) {
    item.kind = Kind::note;
    item.status = Status::none;
  };
  // A star without a blank after it is just text.
  for (const char* const heading : {"* TODO", "* TODO  "}) {
    CHECK(update(file(heading, "", ":KIND:     note\n"), make_note) ==
          file("* ", "", ":KIND:     note\n"));
  }
}

TEST_CASE("New lines follow the file's line endings and indentation") {
  const Change change = [](Item& item) {
    item.scheduled = Timestamp::parse("<2026-12-24 Thu>");
    item.summary = "New";
  };
  const std::string crlf = "* TODO Title\r\n:PROPERTIES:\r\n"
                           ":JR_ID:    A4K7QZ2M\r\n:END:\r\n";
  CHECK(update(crlf, change) ==
        "* TODO Title\r\nSCHEDULED: <2026-12-24 Thu>\r\n:PROPERTIES:\r\n"
        ":JR_ID:    A4K7QZ2M\r\n:SUMMARY:  New\r\n:END:\r\n");
  const std::string indented = "* TODO Title\n  :PROPERTIES:\n"
                               "  :JR_ID:    A4K7QZ2M\n  :END:\n";
  CHECK(update(indented, change) ==
        "* TODO Title\n  SCHEDULED: <2026-12-24 Thu>\n  :PROPERTIES:\n"
        "  :JR_ID:    A4K7QZ2M\n  :SUMMARY:  New\n  :END:\n");
}

TEST_CASE("A property without a value is removed") {
  const std::string text = read_fixture("todo_full.org");
  CHECK(update(text, [](Item& item) { item.author.reset(); }) ==
        replace(text, ":AUTHOR:   alice\n", ""));
  CHECK(update(text, [](Item& item) { item.needs.clear(); }) ==
        replace(text, ":NEEDS:    B7QM2D9X C2P4PP1A\n", ""));
}

TEST_CASE("The last property can go while another is added") {
  CHECK(update(file("* TODO Title", "", ":SUMMARY:  Old\n"), [](Item& item) {
          item.author = "bob";
          item.summary.reset();
        }) == file("* TODO Title", "", ":AUTHOR:   bob\n"));
}

TEST_CASE("Clearing a repeated property doesn't bring back the second one") {
  const Change clear = [](Item& item) { item.author.reset(); };
  const Change set = [](Item& item) { item.author = "carol"; };
  const std::string text =
      file("* TODO Title", "", ":author:   alice\n:AUTHOR:   bob\n");
  CHECK(update(text, clear) ==
        file("* TODO Title", "", ":author:\n:AUTHOR:   bob\n"));
  CHECK(update(text, set) ==
        file("* TODO Title", "", ":author:   carol\n:AUTHOR:   bob\n"));
  // The first one counts even if it's empty.
  CHECK(update(file("* TODO Title", "", ":AUTHOR:\n:AUTHOR: bob\n"), set) ==
        file("* TODO Title", "", ":AUTHOR:   carol\n:AUTHOR: bob\n"));
}

TEST_CASE("List entries change one by one") {
  const auto properties = [](const std::string& line, const Change& change) {
    const std::string text = update(file("* TODO Title", "", line), change);
    const std::size_t begin = text.find("A4K7QZ2M\n") + 9;
    return text.substr(begin, text.find(":END:") - begin);
  };
  const Change need = [](Item& item) { item.needs.push_back(id("D4N5F6G7")); };
  const Change need_nothing = [](Item& item) { item.needs.clear(); };
  const Change add_file = [](Item& item) {
    item.files.push_back({.path = "b c/"});
  };
  // Lowercase IDs and unneeded quotes are left as they are.
  CHECK(properties(":NEEDS: b7qm2d9x\n", need) ==
        ":NEEDS: b7qm2d9x D4N5F6G7\n");
  CHECK(properties(":FILES: \"src/\"\n", add_file) ==
        ":FILES: \"src/\" \"b c/\"\n");
  // What can't be read stays, at the end: an open quote would swallow what
  // follows it.
  CHECK(properties(":NEEDS: oops B7QM2D9X\n", need) ==
        ":NEEDS: B7QM2D9X D4N5F6G7 oops\n");
  CHECK(properties(":NEEDS: oops B7QM2D9X\n", need_nothing) ==
        ":NEEDS: oops\n");
  CHECK(properties(":FILES: src/ \"My Docs\n", add_file) ==
        ":FILES: src/ \"b c/\" \"My Docs\n");
  // Any order can be written.
  CHECK(properties(":PROJECT: a b c\n", [](Item& item) {
          item.projects = {"c", "a"};
        }) == ":PROJECT: c a\n");
}

TEST_CASE("A note keeps :KIND: when it gets a keyword") {
  const Change drop = [](Item& item) { item.status = Status::dropped; };
  CHECK(update(file("* Title", "", ""), drop) ==
        file("* DROPPED Title", "", ":KIND:     note\n"));
  CHECK(update(file("* Title", "", ":KIND: note\n"), drop) ==
        file("* DROPPED Title", "", ":KIND: note\n"));
  // Without it, one that Emacs drops later would look like a dropped TODO.
  CHECK(update(file("* TODO Title", "", ""), [](Item& item) {
          item.status = Status::none;
          item.kind = Kind::note;
        }) == file("* Title", "", ":KIND:     note\n"));
  CHECK(update(file("* Title", "", ":KIND: note\n"), [](Item& item) {
          item.status = Status::todo;
          item.kind = Kind::todo;
        }) == file("* TODO Title", "", ""));
}

TEST_CASE("A date changes where it was read from") {
  const Change reschedule = [](Item& item) {
    item.scheduled = Timestamp::parse("<2026-12-24 Thu>");
  };
  const Change unschedule = [](Item& item) { item.scheduled.reset(); };
  const auto planning = [](const std::string& lines, const Change& change) {
    const std::string text = update(file("* TODO Title", lines, ""), change);
    const std::size_t begin = text.find('\n') + 1;
    return text.substr(begin, text.find(":PROPERTIES:") - begin);
  };
  // The first that can be read counts, on either line.
  CHECK(
      planning("SCHEDULED: <oops> SCHEDULED: <2026-12-22 Tue>\n", reschedule) ==
      "SCHEDULED: <oops> SCHEDULED: <2026-12-24 Thu>\n");
  CHECK(planning("DEADLINE: <2027-01-05 Tue>\nSCHEDULED: <2026-12-22 Tue>\n",
                 reschedule) ==
        "DEADLINE: <2027-01-05 Tue>\nSCHEDULED: <2026-12-24 Thu>\n");
  CHECK(planning("SCHEDULED: <oops>\n", reschedule) ==
        "SCHEDULED: <2026-12-24 Thu>\n");
  CHECK(planning("SCHEDULED: DEADLINE: <2027-01-05 Tue>\n", reschedule) ==
        "SCHEDULED: <2026-12-24 Thu> DEADLINE: <2027-01-05 Tue>\n");
  // Cleared, it's gone from both lines: the second fills in for the first.
  CHECK(planning("SCHEDULED: <2026-12-22 Tue>\n"
                 "SCHEDULED: <2026-12-23 Wed> DEADLINE: <2027-01-05 Tue>\n",
                 unschedule) == "DEADLINE: <2027-01-05 Tue>\n");
}

TEST_CASE("Text after a date outlives a change to the date") {
  const auto with = [](const std::string& planning) {
    return file("* TODO Title", planning, "");
  };
  const Change reschedule = [](Item& item) {
    item.scheduled = Timestamp::parse("<2026-12-24 Thu>");
  };
  const Change unschedule = [](Item& item) { item.scheduled.reset(); };
  CHECK(update(with("SCHEDULED: <2026-12-22 Tue> call Bob\n"), reschedule) ==
        with("SCHEDULED: <2026-12-24 Thu> call Bob\n"));
  CHECK(update(with("SCHEDULED: <2026-12-22 ask Bob> or Eve "
                    "DEADLINE: <2027-01-05 Tue>\n"),
               reschedule) == with("SCHEDULED: <2026-12-24 Thu> ask Bob or Eve "
                                   "DEADLINE: <2027-01-05 Tue>\n"));
  // The line must still start with a field, so the text moves to its end.
  CHECK(update(with("SCHEDULED: <2026-12-22 Tue> call Bob "
                    "DEADLINE: <2027-01-05 Tue>\n"),
               unschedule) == with("DEADLINE: <2027-01-05 Tue> call Bob\n"));
  CHECK(update(with("SCHEDULED: <2026-12-22 Tue> call Bob\n"), [](Item& item) {
          item.scheduled.reset();
          item.deadline = Timestamp::parse("<2027-01-05 Tue>");
        }) == with("DEADLINE: <2027-01-05 Tue> call Bob\n"));
  // After an empty field, it would be read as that field's value.
  CHECK(update(with("DEADLINE: <2027-01-05 Tue> CLOSED: "
                    "SCHEDULED: <2026-12-22 Tue> call Bob\n"),
               unschedule) == with("DEADLINE: <2027-01-05 Tue> call Bob\n"));
  // The words in the brackets are text too, unless they can be a weekday.
  CHECK(update(with("SCHEDULED: <2026-12-22 ask Bob> or Eve\n"), reschedule) ==
        with("SCHEDULED: <2026-12-24 Thu> ask Bob or Eve\n"));
  CHECK(update(with("SCHEDULED: <2026-12-22 Tue Bob 9:00> "
                    "DEADLINE: <2027-01-05 Tue>\n"),
               unschedule) == with("DEADLINE: <2027-01-05 Tue> Bob\n"));
  // The end of a range is part of the date.
  CHECK(update(with("SCHEDULED: <2026-12-22 Tue>--<2026-12-23 Wed> call Bob\n"),
               reschedule) == with("SCHEDULED: <2026-12-24 Thu> call Bob\n"));
}

TEST_CASE("A new date never drops part of the old one without a note") {
  using Texts = std::vector<std::string>;
  using Result = std::pair<std::string, Texts>; // moved and removed
  const auto rescheduled = [](const std::string& planning) {
    const std::string text = file("* TODO Title", planning + "\n", "");
    Item item = parse(text);
    item.scheduled = Timestamp::parse("<2026-12-24 Thu>");
    UpdateNotes notes;
    const std::optional<std::string> result =
        update_item(text, item, {}, &notes);
    REQUIRE(result.has_value());
    CHECK(*result ==
          replace(file("* TODO Title", "SCHEDULED: <2026-12-24 Thu>\n", ""),
                  "Text.\n", notes.moved + "Text.\n"));
    return Result(notes.moved, notes.removed);
  };
  CHECK(rescheduled("SCHEDULED: <2026-12-22 Tue>") == Result("", Texts{}));
  CHECK(rescheduled("SCHEDULED:") == Result("", Texts{}));
  CHECK(rescheduled("SCHEDULED: <soon>") ==
        Result("", Texts{"SCHEDULED <soon>"}));
  CHECK(rescheduled("SCHEDULED: <a>--<b>") ==
        Result("", Texts{"SCHEDULED <a>--<b>"}));
  // Where a date without brackets ends isn't known.
  CHECK(rescheduled("SCHEDULED: 2026-12-22 ask Bob") ==
        Result("ask Bob\n", Texts{"SCHEDULED 2026-12-22"}));
  CHECK(rescheduled("SCHEDULED: <2026-12-22 Tue>--<2026-12-23 Wed>") ==
        Result("", Texts{"SCHEDULED --<2026-12-23 Wed>"}));
  // Maybe a weekday in another language, maybe not.
  CHECK(rescheduled("SCHEDULED: <2026-12-22 Bob>") ==
        Result("", Texts{"SCHEDULED Bob"}));
  CHECK(rescheduled("SCHEDULED: <2026-12-22 Th 3 9:00>") ==
        Result("", Texts{"SCHEDULED Th 3"}));
}

TEST_CASE("Values that can't be read are removed only if told to") {
  const Clear all{
      .scheduled = true, .deadline = true, .needs = true, .files = true};
  // `text` without its dates and dependencies, and what was unreadable.
  const auto cleared = [&](const std::string& text) {
    Item item = parse(text);
    item.scheduled.reset();
    item.deadline.reset();
    item.needs.clear();
    item.files.clear();
    UpdateNotes notes;
    const std::optional<std::string> result =
        update_item(text, item, all, &notes);
    REQUIRE(result.has_value());
    return std::pair(*result, notes.removed);
  };
  using Texts = std::vector<std::string>;

  const std::string damaged = file("* TODO Title", "DEADLINE: <soon>\n", "");
  CHECK(update(damaged, [](Item&) {}) == damaged);
  CHECK(cleared(damaged) ==
        std::pair(file("* TODO Title", "", ""), Texts{"DEADLINE <soon>"}));
  // Next to one that can be read, on any line, and with the end of a range.
  CHECK(cleared(file("* TODO Title",
                     "SCHEDULED: <2026-12-22 Tue> SCHEDULED: soon "
                     "CLOSED: [later]\n"
                     "DEADLINE: <a>--<b> SCHEDULED: <2026-12-23\n",
                     "")) ==
        std::pair(file("* TODO Title", "CLOSED: [later]\n", ""),
                  Texts{"SCHEDULED soon", "SCHEDULED <2026-12-23",
                        "DEADLINE <a>--<b>"}));
  // Without the first :NEEDS:, the second would count.
  CHECK(cleared(file("* TODO Title", "",
                     ":NEEDS:    oops B7QM2D9X\n:NEEDS:    C2MZZZZZ\n")) ==
        std::pair(file("* TODO Title", "", ":NEEDS:\n:NEEDS:    C2MZZZZZ\n"),
                  Texts{"NEEDS oops"}));
  CHECK(cleared(file("* TODO Title", "",
                     ":FILES:    src/ /etc/hosts \"My Docs\n")) ==
        std::pair(file("* TODO Title", "", ""),
                  Texts{"FILES /etc/hosts", "FILES \"My Docs"}));
  // Empty ones aren't unreadable.
  const std::string empty =
      file("* TODO Title", "SCHEDULED: DEADLINE:\n", ":NEEDS:\n");
  CHECK(cleared(empty) == std::pair(empty, Texts{}));
}

TEST_CASE("Clearing has no effect on a value that the item has") {
  const std::string text =
      file("* TODO Title", "DEADLINE: <2026-12-22 Tue> DEADLINE: <soon>\n",
           ":NEEDS:    B7QM2D9X oops\n");
  UpdateNotes notes;
  CHECK(update_item(text, parse(text), {.deadline = true, .needs = true},
                    &notes) == text);
  CHECK(notes.removed.empty());
}

TEST_CASE("A stray line in the drawer doesn't get in the way") {
  const Change set = [](Item& item) { item.author = "carol"; };
  const Change clear = [](Item& item) { item.author.reset(); };
  // Below it, an empty property would look like another drawer.
  const std::string repeated = "* TODO Title\n:PROPERTIES:\nstray\n"
                               ":AUTHOR: alice\n:AUTHOR: bob\n"
                               ":JR_ID: A4K7QZ2M\n:END:\n";
  CHECK(update(repeated, clear) == "* TODO Title\n:PROPERTIES:\n:AUTHOR:\n"
                                   "stray\n:AUTHOR: bob\n"
                                   ":JR_ID: A4K7QZ2M\n:END:\n");
  // The drawer lost its :END:, and the description has one.
  const std::string head = "* TODO Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n";
  const std::string body = "Text.\n#+begin_example\n:END:\n#+end_example\n";
  std::string expected = head;
  expected += ":AUTHOR:   carol\n";
  expected += body;
  CHECK(update(head + body, set) == expected);
}

TEST_CASE("Of two status headings, the first one changes") {
  const std::string text = read_fixture("merged_status.org");
  CHECK(update(text, [](Item& item) { item.priority.reset(); }) ==
        replace(text, "* DONE [#B]", "* DONE"));
  // The second one's CLOSED must not take the place of the first one's.
  const std::string reopened = update(text, [](Item& item) {
    item.status = Status::todo;
    item.closed.reset();
  });
  CHECK(reopened.find("CLOSED:") == reopened.npos);
}

TEST_CASE("A drawer without :END: gets new properties below the others") {
  const Change change = [](Item& item) { item.author = "bob"; };
  const std::string text = "* TODO Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n";
  CHECK(update(text + "Text.\n", change) == text + ":AUTHOR:   bob\nText.\n");
  CHECK(update("* TODO Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M", change) ==
        text + ":AUTHOR:   bob\n");
}

TEST_CASE("A new description replaces the whole old one") {
  const std::string text = read_fixture("todo_full.org");
  const std::size_t begin = text.find("Free-form");
  const std::size_t end = text.find("** Comments");
  REQUIRE(begin != text.npos);
  REQUIRE(end != text.npos);
  const auto with = [&](const std::string& description) {
    return text.substr(0, begin) + description + text.substr(end);
  };
  const auto describe = [](const std::string& description) {
    return [=](Item& item) { item.description = description; };
  };
  CHECK(update(text, describe("New.\n\n** Steps\n- one\n")) ==
        with("New.\n\n** Steps\n- one\n"));
  CHECK(update(text, describe("")) == with(""));
  // And back in, above the comments.
  CHECK(update(with(""), describe("New.\n")) == with("New.\n"));
}

TEST_CASE("A new description goes below the log entries") {
  const std::string text = read_fixture("emacs_logbook.org");
  const Change change = [](Item& item) { item.description = "New.\n"; };
  CHECK(update(text, change) == replace(text, "- Two litres.\n", "New.\n"));
}

TEST_CASE("A first description goes below the property drawer") {
  const Change change = [](Item& item) {
    item.author = "bob";
    item.description = "New.\n";
  };
  // It isn't indented like the drawer.
  const std::string text = "* TODO Title\n  :PROPERTIES:\n  :JR_ID: A4K7QZ2M\n";
  const std::string expected = text + "  :AUTHOR:   bob\n  :END:\nNew.\n";
  CHECK(update(text + "  :END:\n", change) == expected);
  CHECK(update(text + "  :END:", change) == expected); // no final newline
  // Without :END:, both go below the same line, the property first.
  CHECK(update(text, change) == text + "  :AUTHOR:   bob\nNew.\n");
}

TEST_CASE("Description below the comments is replaced too") {
  const std::string head = file("* TODO Title", "", "");
  const std::string comments = "** Comments\n*** [2026-12-20 Sun 09:12] bob\n"
                               "A comment.\n";
  const Change change = [](Item& item) { item.description = "New.\n"; };
  CHECK(update(head + comments + "** Plan\n- one\n", change) ==
        replace(head, "Text.\n", "New.\n") + comments);
}

TEST_CASE("A description that holds a second item can't be replaced") {
  // As a bad merge can leave behind. Replacing would delete the second item.
  const std::string text = file("* TODO Title", "", "") +
                           "* TODO Other\n:PROPERTIES:\n"
                           ":JR_ID:    B7QM2D9X\n:END:\nOther text.\n";
  Item item = parse(text);
  item.description = "New.\n";
  CHECK(update_item(text, item) == std::nullopt);
  item.description.clear();
  CHECK(update_item(text, item) == std::nullopt);
  // The rest of the item can still change.
  CHECK(update(text, [](Item& changed) { changed.title = "New"; }) ==
        replace(text, "* TODO Title", "* TODO New"));
}

TEST_CASE("Expanded mentions change nothing else in the description") {
  // Mixed line endings, text below the comments, no newline at the end.
  const std::string text = file("* TODO Title", "", "") +
                           "See #B7Q, (#d4n5).\r\n\n  Not #B7Q2M here.\n"
                           "** Comments\n*** [2026-12-20 Sun 09:12] bob\n"
                           "About #B7Q.\n** Plan\n- after #D4N";
  const Change change = [](Item& item) {
    item.description = "Text.\nSee #B7QM2D9X, (#D4N5F6G7).\r\n\n"
                       "  Not #B7Q2M here.\n** Plan\n- after #D4N5F6G7";
  };
  std::string expected = replace(text, "#B7Q,", "#B7QM2D9X,");
  expected = replace(expected, "#d4n5)", "#D4N5F6G7)");
  expected = replace(expected, "after #D4N", "after #D4N5F6G7");
  CHECK(update(text, change) == expected);
}

TEST_CASE("Mentions expand in a description that holds a second item") {
  // Unlike replacing the description, this deletes nothing.
  const std::string text =
      file("* TODO Title", "", "") + "* TODO Other\nSee #B7Q.\n";
  const std::string expected = replace(text, "#B7Q", "#B7QM2D9X");
  const Change change = [](Item& item) {
    item.description = replace(item.description, "#B7Q", "#B7QM2D9X");
  };
  CHECK(update(text, change) == expected);
}

TEST_CASE("A description with any other change is replaced as a whole") {
  const std::string head = file("* TODO Title", "", "");
  const std::string comments = "** Comments\n*** [2026-12-20 Sun 09:12] bob\n"
                               "A comment.\n";
  const std::string text = head + comments + "** Plan\nSee #B7Q.\n";
  for (const std::string plan : {
           "See #D4N5F6G7.\n",   // another item
           "See #B7QM.\n",       // not a full ID
           "See #B7QM2D9U.\n",   // not an ID: it has a U
           "See #B7QM2D9XY.\n",  // too long
           "See B7QM2D9X.\n",    // not a mention
           "See #B7QM2D9X!\n",   // other text changed too
           "See #B7QM2D9X.\n\n", // a line added
           "See #B7QM2D9X",      // text removed
       }) {
    CAPTURE(plan);
    const std::string description = "Text.\n** Plan\n" + plan;
    Item item = parse(text);
    item.description = description;
    std::string expected = replace(head, "Text.\n", description);
    expected += plan.ends_with('\n') ? "" : "\n";
    expected += comments;
    CHECK(update_item(text, item) == expected);
  }
}

TEST_CASE("A new description gets the file's line endings") {
  const auto describe = [](const std::string& text,
                           const std::string& description) {
    Item item = parse(text);
    item.description = description;
    return update_item(text, item);
  };
  const std::string crlf = "* TODO Title\r\n:PROPERTIES:\r\n"
                           ":JR_ID: A4K7QZ2M\r\n:END:\r\n";
  const std::string comments = "** Comments\r\n";
  CHECK(describe(crlf + "Old.\r\n" + comments, "One.\nTwo.\r\nThree.") ==
        crlf + "One.\r\nTwo.\r\nThree.\r\n" + comments);
  const std::string lf = file("* TODO Title", "", "");
  CHECK(describe(lf, "One.\r\nTwo.") == replace(lf, "Text.\n", "One.\nTwo.\n"));
}

TEST_CASE("A new comment goes below the last one") {
  const Change change = [](Item& item) {
    item.comments.push_back({.time = time("[2026-12-22 Tue 09:00]"),
                             .author = "bob",
                             .body = "One.\n\nTwo.\n"});
    item.comments.push_back({.time = time("[2026-12-22 Tue 09:05]")});
  };
  const std::string added = "*** [2026-12-22 Tue 09:00] bob\nOne.\n\nTwo.\n"
                            "*** [2026-12-22 Tue 09:05]\n";
  const std::string text = read_fixture("todo_full.org");
  CHECK(update(text, change) == text + added);
  // Not at the end of the file, if description follows the comments.
  const std::string head = file("* TODO Title", "", "");
  const std::string comments = "** Comments\n*** [2026-12-20 Sun 09:12] bob\n"
                               "A comment.\n";
  CHECK(update(head + comments + "** Plan\n- one\n", change) ==
        head + comments + added + "** Plan\n- one\n");
}

TEST_CASE("A first comment comes with a Comments heading") {
  const std::string text = file("* TODO Title", "", "");
  const std::string added = "*** [2026-12-22 Tue 09:00]\nNew.\n";
  const Change change = add_comment("New.\n");
  CHECK(update(text, change) == text + "** Comments\n" + added);
  CHECK(update(text + "** Comments\n", change) ==
        text + "** Comments\n" + added);
  CHECK(update(text + "** Comments\n** Plan\n", change) ==
        text + "** Comments\n" + added + "** Plan\n");
}

TEST_CASE("A comment and a description can be added together") {
  const std::string text = "* TODO Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n";
  const Change change = [](Item& item) {
    item.author = "bob";
    item.description = "New.\n";
    add_comment("Comment.\n")(item);
  };
  const std::string body = "New.\n** Comments\n*** [2026-12-22 Tue 09:00]\n"
                           "Comment.\n";
  CHECK(update(text + ":END:", change) ==
        text + ":AUTHOR:   bob\n:END:\n" + body);
  // Without :END:, all of it goes below the same line.
  CHECK(update(text, change) == text + ":AUTHOR:   bob\n" + body);
}

TEST_CASE("A new comment gets the file's line endings") {
  const std::string text = "* TODO Title\r\n:PROPERTIES:\r\n"
                           ":JR_ID: A4K7QZ2M\r\n:END:\r\nText.";
  Item item = parse(text);
  add_comment("One.\nTwo.\r\nThree.")(item);
  CHECK(update_item(text, item) ==
        text + "\r\n** Comments\r\n*** [2026-12-22 Tue 09:00]\r\n"
               "One.\r\nTwo.\r\nThree.\r\n");
}

TEST_CASE("A comment isn't added below a second item") {
  // It would become that item's comment once the two are separated.
  const std::string head = file("* TODO Title", "", "");
  const std::string comments = "** Comments\n*** [2026-12-20 Sun 09:12]\n"
                               "A comment.\n";
  const std::string other = "* TODO Other\nOther text.\n";
  for (const std::string& text :
       {head + other, head + comments + other + comments}) {
    CAPTURE(text);
    Item item = parse(text);
    add_comment("New.\n")(item);
    CHECK(update_item(text, item) == std::nullopt);
  }
  CHECK(update(head + comments + other, add_comment("New.\n")) ==
        head + comments + "*** [2026-12-22 Tue 09:00]\nNew.\n" + other);
}

TEST_CASE("Expanded mentions change nothing else in the comments") {
  // Mixed line endings, a second Comments heading with text of the comment
  // above it, description in between, no newline at the end.
  const std::string text = file("* TODO Title", "", "") +
                           "** Comments\n*** [2026-12-20 Sun 09:12]  bob\n"
                           "See #B7Q, (#d4n5).\r\n\n  Not #B7Q2M here.\n"
                           "*** [2026-12-20 Sun 09:15]\n"
                           "*** [2026-12-20 Sun 09:20] eve\nUnchanged #B7Q.\n"
                           "** Plan\n- one\n** Comments\nMore.\n"
                           "*** [2026-12-21 Mon 10:00]\nAfter #D4N";
  const Change change = [](Item& item) {
    REQUIRE(item.comments.size() == 4);
    item.comments[0].body =
        "See #B7QM2D9X, (#D4N5F6G7).\r\n\n  Not #B7Q2M here.\n";
    item.comments[3].body = "After #D4N5F6G7";
  };
  std::string expected = replace(text, "#B7Q,", "#B7QM2D9X,");
  expected = replace(expected, "#d4n5)", "#D4N5F6G7)");
  expected = replace(expected, "After #D4N", "After #D4N5F6G7");
  CHECK(update(text, change) == expected);
}

TEST_CASE("Mentions expand while a comment and a description are added") {
  const std::string head = file("* TODO Title", "", "");
  const std::string comments = "** Comments\n*** [2026-12-20 Sun 09:12] bob\n"
                               "See #B7Q.";
  const Change change = [](Item& item) {
    item.description = "New.\n";
    item.comments.front().body = "See #B7QM2D9X.";
    add_comment("Newer.\n")(item);
  };
  Item item = parse(head + comments);
  change(item);
  // The old comment gets the newline it lacked.
  CHECK(update_item(head + comments, item) ==
        replace(head, "Text.\n", "New.\n") +
            replace(comments, "#B7Q", "#B7QM2D9X") +
            "\n*** [2026-12-22 Tue 09:00]\nNewer.\n");
}

TEST_CASE("Mentions expand in comments below a second item") {
  // Unlike adding a comment, this moves nothing into the other item.
  const std::string text = file("* TODO Title", "", "") +
                           "* TODO Other\n** Comments\n"
                           "*** [2026-12-20 Sun 09:12]\nSee #B7Q.\n";
  const Change change = [](Item& item) {
    item.comments.front().body = "See #B7QM2D9X.\n";
  };
  CHECK(update(text, change) == replace(text, "#B7Q", "#B7QM2D9X"));
}

TEST_CASE("Existing comments can't be changed in any other way") {
  const std::string text = file("* TODO Title", "", "") +
                           "** Comments\n*** [2026-12-20 Sun 09:12] bob\n"
                           "See #B7Q.\n";
  for (const Change& change : std::vector<Change>{
           [](Item& item) { item.comments[0].body = "See #D4N5F6G7.\n"; },
           [](Item& item) { item.comments[0].body = "See #B7QM2D9X!\n"; },
           [](Item& item) { item.comments[0].body = "See #B7QM2D9X."; },
           [](Item& item) {
             item.comments[0].body = "See #B7QM2D9X.\n";
             item.comments[0].author = "eve";
           },
           [](Item& item) {
             item.comments[0].body = "See #B7QM2D9X.\n";
             item.comments[0].time = time("[2026-12-20 Sun 09:13]");
           },
       }) {
    Item item = parse(text);
    change(item);
    CHECK(update_item(text, item) == std::nullopt);
  }
}

TEST_CASE("Existing comments can't be rewritten or removed") {
  const std::string text = read_fixture("todo_full.org");
  for (const Change& change : std::vector<Change>{
           [](Item& item) { item.comments.pop_back(); },
           [](Item& item) { item.comments.front().body = "Other.\n"; },
           [](Item& item) { item.comments.front().author = "bob"; },
           [](Item& item) {
             item.comments.insert(item.comments.begin(), item.comments.back());
           },
       }) {
    Item item = parse(text);
    change(item);
    CHECK(update_item(text, item) == std::nullopt);
  }
}

TEST_CASE("A new log entry goes to the top of the first drawer") {
  const std::string head = file("* TODO Title", "", "");
  const std::string old = "- Note taken on [2026-12-20 Sun 09:00]\n";
  // `log` with `expected` in its place, below the property drawer.
  const auto check = [&](const std::string& log, const std::string& expected) {
    CAPTURE(log);
    CHECK(update(replace(head, "Text.\n", log + "Text.\n"),
                 add_log(log_entry())) ==
          replace(head, "Text.\n", expected + "Text.\n"));
  };
  const std::string added = ":LOGBOOK:\n" + log_entry();
  const std::string drawer = ":LOGBOOK:\n" + old + ":END:\n";
  check(drawer, added + old + ":END:\n");
  check(":logbook:\n:end:\n", ":logbook:\n" + log_entry() + ":end:\n");
  check(old + "\n" + drawer + old, old + "\n" + added + old + ":END:\n" + old);
  check(drawer + drawer, added + old + ":END:\n" + drawer);
}

TEST_CASE("Without a drawer, a new log entry comes with one") {
  const std::string head = replace(file("* TODO Title", "", ""), "Text.\n", "");
  const std::string drawer = ":LOGBOOK:\n" + log_entry() + ":END:\n";
  // Org would end a drawer around this note at its indented :END:.
  const std::string note = "- Note taken on [2026-12-20 Sun 09:00] \\\\\n"
                           "  One.\n  :END:\n  Two.\n";
  for (const std::string& below :
       {std::string(), std::string("Text.\n"), std::string("\nText.\n"),
        note + "Text.\n", std::string(":LOGBOOK:\nNever closed.\n** Plan\n"),
        "Text.\n" + drawer, "** Plan\n" + drawer}) {
    CAPTURE(below);
    CHECK(update(head + below, add_log(log_entry())) == head + drawer + below);
  }
}

TEST_CASE("A new log entry is indented like the drawer") {
  const std::string start = "* TODO Title\n  :PROPERTIES:\n"
                            "  :JR_ID: A4K7QZ2M\n  :END:\n";
  const std::string old = "- Note taken on [2026-12-20 Sun 09:00]\n";
  const auto add = [&](const std::string& log) {
    Item item = parse(start + log);
    add_log("- Note taken on [2026-12-22 Tue 09:00] \\\\\n  One.\n\n  Two.\n")(
        item);
    return update_item(start + log, item);
  };
  const auto added = [](const std::string& indentation) {
    return indentation + "- Note taken on [2026-12-22 Tue 09:00] \\\\\n" +
           indentation + "  One.\n\n" + indentation + "  Two.\n";
  };
  CHECK(add("") == start + "  :LOGBOOK:\n" + added("  ") + "  :END:\n");
  // As in org, how the old entries are indented doesn't matter.
  CHECK(add("\t:LOGBOOK:\n" + old + "\t:END:\n") ==
        start + "\t:LOGBOOK:\n" + added("\t") + old + "\t:END:\n");
}

TEST_CASE("A new log entry gets the file's line endings") {
  const std::string text = "* TODO Title\r\n:PROPERTIES:\r\n"
                           ":JR_ID: A4K7QZ2M\r\n:END:";
  Item item = parse(text);
  item.logbook = "- Note taken on [2026-12-22 Tue 09:00] \\\\\n  One.";
  CHECK(update_item(text, item) ==
        text + "\r\n:LOGBOOK:\r\n- Note taken on [2026-12-22 Tue 09:00] \\\\"
               "\r\n  One.\r\n:END:\r\n");
}

TEST_CASE("A log entry can be added together with everything else") {
  const std::string text = "* TODO Title\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n";
  const Change change = [](Item& item) {
    item.last_repeat = time("[2026-12-22 Tue 09:00]");
    item.description = "New.\n";
    add_log(log_entry())(item);
    add_comment("Comment.\n")(item);
  };
  const std::string property = ":LAST_REPEAT: [2026-12-22 Tue 09:00]\n";
  const std::string body = ":LOGBOOK:\n" + log_entry() +
                           ":END:\nNew.\n** Comments\n"
                           "*** [2026-12-22 Tue 09:00]\nComment.\n";
  CHECK(update(text + ":END:\n", change) == text + property + ":END:\n" + body);
  // Without :END:, all of it goes below the same line.
  CHECK(update(text, change) == text + property + body);
}

TEST_CASE("Existing log entries can't be changed or removed") {
  const std::string text = read_fixture("emacs_logbook.org");
  const std::string log = parse(text).logbook;
  for (const std::string& changed :
       {std::string(), log.substr(log.find('\n') + 1), log + log_entry(),
        log_entry() + replace(log, "2026-12-21", "2026-12-22"),
        // Without a newline, it would run into the next entry.
        std::string("- Note taken on [2026-12-22 Tue 09:00]") + log}) {
    CAPTURE(changed);
    Item item = parse(text);
    item.logbook = changed;
    CHECK(update_item(text, item) == std::nullopt);
  }
}

TEST_CASE("Only a file with the same item can be updated") {
  const Item item = parse(read_fixture("todo_full.org"));
  CHECK(update_item("no item\n", item) == std::nullopt);
  CHECK(update_item(read_fixture("note.org"), item) == std::nullopt);
}
