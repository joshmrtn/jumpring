#include "core/org_layout.hpp"

#include "core/finding.hpp"
#include "doctest/doctest.h"
#include "fixture.hpp"

#include <string>
#include <vector>

using jumpring::Finding;
using jumpring::Severity;

namespace {

using Texts = std::vector<std::string>;

std::vector<Finding> notes(const std::string& text) {
  return jumpring::layout_notes(text, parse_item(text));
}

Texts messages(const std::string& text) {
  Texts result;
  for (const Finding& finding : notes(text)) {
    CHECK(finding.severity == Severity::note);
    CHECK(finding.item);
    CHECK_FALSE(finding.fix.empty());
    result.push_back(finding.message);
  }
  return result;
}

const char* const top = "#+TODO: TODO | DONE DROPPED\n";

// An item with these lines below its heading and above its :END:.
std::string item(const std::string& heading, const std::string& properties,
                 const std::string& body = "") {
  return top + heading + "\n:PROPERTIES:\n:JR_ID:    A4K7QZ2M\n" + properties +
         ":END:\n" + body;
}

} // namespace

TEST_CASE("layout_notes has nothing on files in jr's own layout") {
  for (const char* const name :
       {"todo_full.org", "todo_minimal.org", "note.org", "emacs_logbook.org"}) {
    CAPTURE(name);
    CHECK(notes(read_fixture(name)).empty());
  }
}

TEST_CASE("layout_notes ignores line endings") {
  CHECK(notes(read_fixture("emacs_crlf.org")).empty());
  CHECK(notes(item("* TODO Title", "", "No newline at the end")).empty());
}

TEST_CASE("layout_notes ignores the order of the properties and the dates") {
  CHECK(notes(item("* DONE Title\n"
                   "CLOSED: [2026-12-21 Mon 11:15] DEADLINE: <2027-01-05 Tue> "
                   "SCHEDULED: <2026-12-22 Tue>",
                   ":STYLE:    habit\n:SUMMARY:  One\n:AUTHOR:   alice\n"))
            .empty());
}

TEST_CASE("layout_notes points at the first line that jr writes differently") {
  const auto line = [](int number) {
    return Texts{"line " + std::to_string(number) + ": not in jr's layout"};
  };
  // Tags lined up on the right, and a file that's indented.
  CHECK(messages(read_fixture("emacs_done.org")) == line(2));
  CHECK(messages(read_fixture("emacs_indented.org")) == line(3));
  // Log entries without a drawer, or with a blank line above them.
  CHECK(messages(read_fixture("emacs_repeat.org")) == line(9));
  CHECK(messages(read_fixture("emacs_note.org")) == line(9));

  CHECK(messages("* TODO Title\n:PROPERTIES:\n:JR_ID:    A4K7QZ2M\n:END:\n") ==
        line(1));
  CHECK(messages("#+TITLE: x\n" + item("* TODO Title", "")) == line(1));
  CHECK(messages(top + std::string("\n") +
                 item("* TODO Title", "").substr(std::string(top).size())) ==
        line(2));
  CHECK(messages(item("*  TODO Title", "")) == line(2));
  // The wrong day of the week.
  CHECK(messages(item("* TODO Title\nSCHEDULED: <2026-12-22 Mon>", "")) ==
        line(3));
  CHECK(messages(item("* TODO Title\nSCHEDULED:  <2026-12-22 Tue>", "")) ==
        line(3));
  CHECK(messages(item("* TODO Title", ":SUMMARY: One\n")) == line(5));
  CHECK(messages(item("* TODO Title", ":summary:  One\n")) == line(5));
  CHECK(messages(item("* TODO Title", ":SUMMARY:\n")) == line(5));
  CHECK(messages(item("* TODO Title", ":STYLE:    habit \n")) == line(5));
  CHECK(messages(item("* TODO Title", ":NEEDS:    b7qm2d9x\n")) == line(5));
  CHECK(messages(item("* TODO Title", "",
                      "** Comments\n***  [2026-12-20 Sun 09:12]\nOne\n")) ==
        line(7));
  CHECK(messages(item("* TODO Title", "", "** Comments\n")) == line(6));
  CHECK(messages(item("* TODO Title", "",
                      "** Comments\n*** [2026-12-20 Sun 09:12]\nOne\n"
                      "** Comments\n*** [2026-12-20 Sun 09:12]\nTwo\n")) ==
        line(9));
}

TEST_CASE("layout_notes says how jr would write the line") {
  const auto fix = [](const std::string& text) {
    const std::vector<Finding> findings = notes(text);
    REQUIRE(findings.size() == 1);
    return findings[0].fix;
  };
  CHECK(fix(item("* TODO Title    :a:", "")) ==
        "harmless; jr writes it like this: * TODO Title :a:");
  CHECK(fix(item("* TODO Title\n  SCHEDULED: <2026-12-22 Mon>", "")) ==
        "harmless; jr writes it like this: SCHEDULED: <2026-12-22 Tue>");
  CHECK(fix(item("* TODO Title", ":author: alice\n")) ==
        "harmless; jr writes it like this: :AUTHOR:   alice");
  CHECK(fix(item("* TODO Title", ":SUMMARY:\n")) ==
        "harmless; jr leaves it out");
}

TEST_CASE("layout_notes leaves a heading without a title to validate()") {
  for (const char* const heading : {"* TODO", "* TODO ", "* TODO :a:"}) {
    CAPTURE(heading);
    CHECK(notes(item(heading, "")).empty());
    CHECK(messages(item(heading, ":SUMMARY: One\n")) ==
          Texts{"line 5: not in jr's layout"});
  }
}

TEST_CASE("layout_notes reports a note without :KIND: note") {
  const std::vector<Finding> findings = notes(item("* Title", ""));
  REQUIRE(findings.size() == 1);
  CHECK(findings[0].key == "no-kind A4K7QZ2M");
  CHECK(findings[0].severity == Severity::note);
  CHECK(notes(item("* Title", ":KIND:     note\n")).empty());
  CHECK(notes(item("* Title", ":KIND:\n")).size() == 2); // also the empty line
}

TEST_CASE("layout_notes reports text below the comments") {
  const std::string comment = "** Comments\n*** [2026-12-20 Sun 09:12]\nOne\n";
  const std::vector<Finding> findings =
      notes(item("* TODO Title", "", "Text\n" + comment + "** Plan\nMore\n"));
  REQUIRE(findings.size() == 1);
  CHECK(findings[0].key == "below-comments A4K7QZ2M");
  CHECK(findings[0].message == "line 10: below the comments: ** Plan");
  CHECK(notes(item("* TODO Title", "", "** Plan\nMore\n" + comment)).empty());
}

TEST_CASE("layout_notes has nothing on a file with findings") {
  CHECK(notes(item("  * TODO Title", "")).empty()); // no heading
  CHECK(notes(item("* TODO  [#Z]  Title", "")).empty());
  CHECK(notes(read_fixture("merged_status.org")).empty());
}
