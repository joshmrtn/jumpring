#include "core/validate.hpp"

#include "doctest/doctest.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

using jumpring::FilePath;
using jumpring::Finding;
using jumpring::Id;
using jumpring::Item;
using jumpring::Kind;
using jumpring::ParsedRegistry;
using jumpring::Project;
using jumpring::Severity;
using jumpring::Snapshot;
using jumpring::Status;
using jumpring::Timestamp;
using jumpring::unknown_projects;
using jumpring::unused_projects;
using jumpring::validate;

namespace {

using Keys = std::vector<std::string>;

// "A" is short for A0000000.
Id id(std::string_view text) {
  std::string full(text);
  full.resize(Id::length, '0');
  return Id::parse(full).value();
}

Item todo(const Id& id, std::vector<Id> needs = {}) {
  return {.id = id,
          .title = "Title",
          .status = Status::todo,
          .kind = Kind::todo,
          .needs = std::move(needs)};
}

Item note(const Id& id) { return {.id = id, .title = "Title"}; }

Item with_status(Item item, Status status) {
  item.status = status;
  return item;
}

Item scheduled(Item item, std::string_view time) {
  item.scheduled = Timestamp::parse(time).value();
  return item;
}

Item in_projects(Item item, std::vector<std::string> projects) {
  item.projects = std::move(projects);
  return item;
}

std::vector<Finding> check(std::vector<Item> items,
                           std::vector<Id> unreadable = {}) {
  return validate(Snapshot(std::move(items), std::move(unreadable)));
}

// The keys of the findings, which must all have this severity.
Keys keys(const std::vector<Finding>& findings, Severity severity) {
  Keys result;
  for (const Finding& finding : findings) {
    CHECK(finding.severity == severity);
    result.push_back(finding.key);
  }
  return result;
}

Keys errors(const std::vector<Finding>& findings) {
  return keys(findings, Severity::error);
}

Keys warnings(const std::vector<Finding>& findings) {
  return keys(findings, Severity::warning);
}

} // namespace

TEST_CASE("validate finds nothing wrong with good items") {
  CHECK(check({}).empty());
  CHECK(check({todo(id("A"), {id("B")}), todo(id("B"))}).empty());
  CHECK(check({todo(id("A"), {id("B")}),
               with_status(todo(id("B")), Status::done)})
            .empty());
  CHECK(check({note(id("A")), with_status(note(id("B")), Status::dropped)})
            .empty());
}

TEST_CASE("validate: an item needs a title") {
  Item item = todo(id("A"));
  item.title = "";
  CHECK(errors(check({item})) == Keys{"no-title A0000000"});
}

TEST_CASE("validate: a note is never TODO or DONE") {
  const Keys expected{"note-status A0000000"};
  CHECK(errors(check({with_status(note(id("A")), Status::todo)})) == expected);
  CHECK(errors(check({with_status(note(id("A")), Status::done)})) == expected);
}

TEST_CASE("validate: a dependency must be on another TODO") {
  const Keys expected{"bad-dependency A0000000 B0000000"};

  SUBCASE("not a missing item") {
    const std::vector<Finding> findings = check({todo(id("A"), {id("B")})});
    REQUIRE(errors(findings) == expected);
    CHECK(findings[0].item == id("A"));
    CHECK(findings[0].message == "needs B0000000, which doesn't exist");
    CHECK(findings[0].fix == "run: jr dep A0000000 rm B0000000");
  }
  SUBCASE("not itself") {
    CHECK(errors(check({todo(id("A"), {id("A")})})) ==
          Keys{"bad-dependency A0000000 A0000000"});
  }
  SUBCASE("not a note") {
    CHECK(errors(check({todo(id("A"), {id("B")}), note(id("B"))})) == expected);
  }
  SUBCASE("not a repeating item") {
    CHECK(errors(check({todo(id("A"), {id("B")}),
                        scheduled(todo(id("B")), "<2026-12-22 Tue +1w>")})) ==
          expected);
    Item due = todo(id("B"));
    due.deadline = Timestamp::parse("<2026-12-22 Tue .+1d/3d>");
    CHECK(errors(check({todo(id("A"), {id("B")}), due})) == expected);
  }
  SUBCASE("one error is enough, even if the other is dropped") {
    CHECK(errors(check({todo(id("A"), {id("B")}),
                        with_status(note(id("B")), Status::dropped)})) ==
          expected);
    CHECK(errors(check(
              {todo(id("A"), {id("B")}),
               with_status(scheduled(todo(id("B")), "<2026-12-22 Tue +1w>"),
                           Status::dropped)})) == expected);
  }
  SUBCASE("whatever the status of the item that needs it") {
    CHECK(errors(check({with_status(todo(id("A"), {id("B")}),
                                    Status::done)})) == expected);
    CHECK(errors(check({with_status(todo(id("A"), {id("B")}),
                                    Status::dropped)})) == expected);
  }
  SUBCASE("one error, even if it's listed twice") {
    CHECK(errors(check({todo(id("A"), {id("B"), id("B")})})) == expected);
  }
  SUBCASE("one error for each") {
    CHECK(errors(check({todo(id("A"), {id("B"), id("A")})})) ==
          Keys{"bad-dependency A0000000 B0000000",
               "bad-dependency A0000000 A0000000"});
  }
}

TEST_CASE("validate: these dates don't make an item repeating") {
  CHECK(check({todo(id("A"), {id("B")}),
               scheduled(todo(id("B")), "<2026-12-22 Tue>")})
            .empty());
  // Org ignores repeaters in [...].
  CHECK(check({todo(id("A"), {id("B")}),
               scheduled(todo(id("B")), "[2026-12-22 Tue +1w]")})
            .empty());
  // Emacs writes +0d to cancel a repeater.
  CHECK(check({todo(id("A"), {id("B")}),
               scheduled(todo(id("B")), "<2026-12-22 Tue +0d>")})
            .empty());
}

TEST_CASE("validate: needing an unreadable item is no problem of its own") {
  CHECK(check({todo(id("A"), {id("B")})}, {id("B")}).empty());
  CHECK(check({with_status(todo(id("A"), {id("B")}), Status::done)}, {id("B")})
            .empty());
}

TEST_CASE("validate: a note needs nothing") {
  Item item = note(id("A"));
  item.needs = {id("B")};
  CHECK(errors(check({item, todo(id("B"))})) ==
        Keys{"note-needs A0000000 B0000000"});
}

TEST_CASE("validate warns about an open item that needs a dropped one") {
  const Item dropped = with_status(todo(id("B")), Status::dropped);
  CHECK(warnings(check({todo(id("A"), {id("B")}), dropped})) ==
        Keys{"needs-dropped A0000000 B0000000"});
  CHECK(check({with_status(todo(id("A"), {id("B")}), Status::done), dropped})
            .empty());
  CHECK(check({with_status(todo(id("A"), {id("B")}), Status::dropped), dropped})
            .empty());
}

TEST_CASE("validate warns about a DONE item that needs an open one") {
  const std::vector<Finding> findings = check(
      {with_status(todo(id("A"), {id("B")}), Status::done), todo(id("B"))});
  REQUIRE(warnings(findings) == Keys{"done-needs-open A0000000 B0000000"});
  CHECK(findings[0].fix ==
        "run: jr dep A0000000 rm B0000000, or: jr reopen A0000000");
  CHECK(check({with_status(todo(id("A"), {id("B")}), Status::dropped),
               todo(id("B"))})
            .empty());
}

TEST_CASE("validate: a bare path needs exactly one project") {
  Item item = todo(id("A"));
  item.files = {FilePath::parse("src/auth/").value(),
                FilePath::parse("infra:auth/").value(),
                FilePath::parse("~/.config/git/").value(),
                FilePath::parse("\"my notes.txt\"").value()};
  const Keys expected{"bare-path A0000000 src/auth/",
                      "bare-path A0000000 \"my notes.txt\""};
  SUBCASE("not none") { CHECK(errors(check({item})) == expected); }
  SUBCASE("not two") {
    item.projects = {"web", "infra"};
    CHECK(errors(check({item})) == expected);
  }
  SUBCASE("one is right") {
    item.projects = {"web"};
    CHECK(check({item}).empty());
  }
}

TEST_CASE("validate reports in order of ID, whatever the order of the items") {
  CHECK(errors(check({{.id = id("B")}, {.id = id("A")}})) ==
        Keys{"no-title A0000000", "no-title B0000000"});
}

TEST_CASE("validate reports each dependency on a cycle, with one message") {
  const std::vector<Finding> findings =
      check({todo(id("B"), {id("C")}), todo(id("C"), {id("A")}),
             todo(id("A"), {id("B"), id("D")}), todo(id("D"))});
  REQUIRE(errors(findings) == Keys{"cycle A0000000 B0000000",
                                   "cycle B0000000 C0000000",
                                   "cycle C0000000 A0000000"});
  CHECK_FALSE(findings[1].item); // it's about all of them
  for (const Finding& finding : findings) {
    CHECK(finding.message ==
          "cycle: A0000000 -> B0000000 -> C0000000 -> A0000000");
    CHECK(finding.fix == "run one of: jr dep A0000000 rm B0000000, "
                         "jr dep B0000000 rm C0000000, "
                         "jr dep C0000000 rm A0000000");
  }
}

TEST_CASE("validate reports cycles that share an item together") {
  const Item first = todo(id("A"), {id("B")});
  const Item last = todo(id("C"), {id("B")});
  const std::vector<Finding> findings =
      check({first, todo(id("B"), {id("A"), id("C")}), last});
  REQUIRE(errors(findings) ==
          Keys{"cycle A0000000 B0000000", "cycle B0000000 A0000000",
               "cycle B0000000 C0000000", "cycle C0000000 B0000000"});
  for (const Finding& finding : findings) {
    CHECK(finding.message == "overlapping cycles: A0000000 needs B0000000; "
                             "B0000000 needs A0000000, C0000000; "
                             "C0000000 needs B0000000");
    CHECK(finding.fix == "run some of these, until no cycle is left: "
                         "jr dep A0000000 rm B0000000, "
                         "jr dep B0000000 rm A0000000, "
                         "jr dep B0000000 rm C0000000, "
                         "jr dep C0000000 rm B0000000");
  }
  // Breaking one of the cycles adds no key, so it isn't refused.
  CHECK(errors(check({first, todo(id("B"), {id("A")}), last})) ==
        Keys{"cycle A0000000 B0000000", "cycle B0000000 A0000000"});
}

TEST_CASE("validate: an item that needs itself is not a cycle as well") {
  CHECK(errors(check(
            {todo(id("A"), {id("A"), id("B")}), todo(id("B"), {id("A")})})) ==
        Keys{"bad-dependency A0000000 A0000000", "cycle A0000000 B0000000",
             "cycle B0000000 A0000000"});
}

TEST_CASE("unknown_projects has one finding for each name") {
  const Snapshot snapshot({in_projects(todo(id("A")), {"webapp", "My Docs"}),
                           in_projects(todo(id("B")), {"webapp", "webapp"}),
                           in_projects(todo(id("C")), {"infra"}),
                           todo(id("D"))},
                          {});
  const std::vector<Finding> findings =
      unknown_projects(snapshot, {.projects = {Project{.name = "infra"}}});
  REQUIRE(keys(findings, Severity::warning) ==
          Keys{"unknown-project My Docs", "unknown-project webapp"});
  CHECK_FALSE(findings[0].item);
  // Quoted, as it must be in projects.org.
  CHECK(findings[0].fix.find("- \"My Docs\" :: HASH") != std::string::npos);
  CHECK(findings[1].message == "project webapp isn't in projects.org, but has "
                               "items: A0000000, B0000000");
}

TEST_CASE("unknown_projects tells upper from lower case") {
  const Snapshot snapshot({in_projects(todo(id("A")), {"Webapp"})}, {});
  const std::vector<Project> projects = {{.name = "webapp"}};
  CHECK(keys(unknown_projects(snapshot, {.projects = projects}),
             Severity::warning) == Keys{"unknown-project Webapp"});
  CHECK(keys(unused_projects(snapshot, projects), Severity::note) ==
        Keys{"unused-project webapp"});
}

TEST_CASE("unused_projects leaves out projects that any item is in") {
  const Snapshot snapshot(
      {in_projects(with_status(todo(id("A")), Status::done), {"b", "a"})}, {});
  CHECK(keys(unused_projects(snapshot, {{.name = "c"}, {.name = "a"}}),
             Severity::note) == Keys{"unused-project c"});
}

TEST_CASE("unknown_projects doesn't suggest a line that may be there") {
  const Snapshot snapshot({in_projects(todo(id("A")), {"webapp"})}, {});
  const ParsedRegistry registry =
      jumpring::parse_registry("- webapp : :PRIVATE:\n");
  const std::vector<Finding> findings = unknown_projects(snapshot, registry);
  REQUIRE(keys(findings, Severity::warning) == Keys{"unknown-project webapp"});
  // A second line for it would lack the :PRIVATE: of the first.
  CHECK(findings[0].fix == "first fix the lines in projects.org that jr can't "
                           "read: the project may be on one of them");
}

TEST_CASE("unknown_projects has an error for each item with paths in one") {
  Item item = in_projects(todo(id("A")), {"webapp"});
  item.files = {
      {.kind = FilePath::Kind::project, .project = "infra", .path = "b"},
      {.kind = FilePath::Kind::project, .project = "webapp", .path = "b"},
      {.kind = FilePath::Kind::project, .project = "My Docs", .path = "b"},
      {.kind = FilePath::Kind::project, .project = "infra", .path = "a"},
      {.kind = FilePath::Kind::repo_relative, .path = "a"},
      {.kind = FilePath::Kind::home, .path = "a"}};
  Item other = item;
  other.id = id("B");
  const std::vector<Finding> findings = unknown_projects(
      Snapshot({item, other}, {}), {.projects = {Project{.name = "webapp"}}});
  CHECK(keys(findings, Severity::error) ==
        Keys{"unknown-file-project A0000000 My Docs",
             "unknown-file-project A0000000 infra",
             "unknown-file-project B0000000 My Docs",
             "unknown-file-project B0000000 infra"});
  CHECK(findings.at(0).item == id("A"));

  // The project may be on the line that can't be read.
  const std::vector<Finding> unsure = unknown_projects(
      Snapshot({item}, {}), jumpring::parse_registry("- infra : abc\n"
                                                     "- webapp ::\n"));
  CHECK(unsure.at(0).fix.starts_with("first fix the lines in projects.org"));
}

TEST_CASE("unused_projects leaves out projects that attached files are in") {
  Item item = in_projects(todo(id("A")), {"webapp"});
  item.files = {
      {.kind = FilePath::Kind::project, .project = "infra", .path = "auth/"}};
  CHECK(unused_projects(Snapshot({item}, {}),
                        {{.name = "webapp"}, {.name = "infra"}})
            .empty());
}
