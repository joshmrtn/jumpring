#include "core/registry.hpp"

#include "doctest/doctest.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

using jumpring::add_project;
using jumpring::add_roots;
using jumpring::Finding;
using jumpring::parse_registry;
using jumpring::ParsedRegistry;
using jumpring::Project;
using jumpring::Severity;

namespace {

// Root commit hashes, which have 40 digits, or 64 in a SHA-256 repo.
std::string hash(char digit) { return std::string().append(40, digit); }
std::string long_hash(char digit) { return std::string().append(64, digit); }

// The projects in `text`, which must have nothing wrong with it.
std::vector<Project> projects(std::string_view text) {
  const ParsedRegistry parsed = parse_registry(text);
  for (const Finding& finding : parsed.findings) {
    FAIL_CHECK(finding.message);
  }
  return parsed.projects;
}

// The only finding in `text`.
Finding finding(std::string_view text) {
  const ParsedRegistry parsed = parse_registry(text);
  REQUIRE(parsed.findings.size() == 1);
  return parsed.findings.front();
}

} // namespace

TEST_CASE("parse_registry reads names, hashes, paths and flags") {
  const std::vector<Project> expected = {
      {.name = "webapp", .roots = {hash('a'), long_hash('1')}},
      {.name = "notes", .roots = {hash('b')}, .is_private = true},
      {.name = "My Docs", .paths = {"~/projects/My Docs"}}};
  CHECK(projects("#+JR_FORMAT: 1\n"
                 "# my projects\n"
                 "\n"
                 "- webapp :: " +
                 hash('a') + ' ' + long_hash('1') +
                 "\n"
                 "- notes :: :PRIVATE: " +
                 hash('b') +
                 "\n"
                 "- \"My Docs\" :: ~/projects/My Docs\n") == expected);
}

TEST_CASE("parse_registry reads what an editor or a person may write") {
  const std::vector<Project> expected = {
      {.name = "webapp", .roots = {hash('a')}, .is_private = true}};
  SUBCASE("CRLF") {
    CHECK(projects("- webapp :: :PRIVATE: " + hash('a') + "\r\n") == expected);
  }
  SUBCASE("no newline at the end") {
    CHECK(projects("- webapp :: :PRIVATE: " + hash('a')) == expected);
  }
  SUBCASE("another bullet, indented, with more spaces") {
    CHECK(projects("  +  webapp  ::  :private:  " + hash('a') + "  \n") ==
          expected);
  }
  SUBCASE("the flag at the end") {
    CHECK(projects("- webapp :: " + hash('a') + " :PRIVATE:\n") == expected);
  }
}

TEST_CASE("parse_registry reads all kinds of absolute paths") {
  for (const std::string path :
       {"~", "~/a", "~\\a", "/srv/a  b", "C:/a", "c:\\a", R"(\\server\a)"}) {
    CAPTURE(path);
    CHECK(projects("- x :: " + path + '\n') ==
          std::vector<Project>{{.name = "x", .paths = {path}}});
  }
}

TEST_CASE("parse_registry ends a path at a flag or hash") {
  // As part of the path, they would be lost, and the project public.
  const std::vector<Project> expected = {{.name = "x",
                                          .roots = {hash('a')},
                                          .paths = {"~/a  b"},
                                          .is_private = true}};
  CHECK(projects("- x :: " + hash('a') + " ~/a  b :PRIVATE:\n") == expected);
  CHECK(projects("- x :: ~/a  b :PRIVATE: " + hash('a') + '\n') == expected);
  CHECK(projects("- x :: ~/a  b " + hash('a') + " :private:\n") == expected);
  CHECK(finding("- x :: ~/a :PRIVATE: b\n").key == "bad-project-value x b");
}

TEST_CASE("parse_registry joins lines with the same name") {
  const std::vector<Project> expected = {{.name = "webapp",
                                          .roots = {hash('a'), hash('b')},
                                          .paths = {"~/webapp"},
                                          .is_private = true},
                                         {.name = "other"}};
  CHECK(projects("- webapp :: " + hash('a') + "\n- other ::\n- webapp :: " +
                 ":PRIVATE: " + hash('a') + ' ' + hash('b') +
                 "\n- webapp :: ~/webapp\n- webapp :: ~/webapp\n") == expected);
}

TEST_CASE("parse_registry allows the same hash in two projects") {
  // Forks have the same root commit, and can be told apart by hand.
  CHECK(
      projects("- a :: " + hash('a') + "\n- b :: " + hash('a') + '\n').size() ==
      2);
}

TEST_CASE("parse_registry reports lines it can't read") {
  for (const std::string line :
       {"webapp :: ~/a", "- webapp", "- webapp ~/a", "- My Docs :: ~/a",
        "- \"My Docs :: ~/a", "- \"\" :: ~/a", "- :: ~/a", "-webapp :: ~/a",
        "* webapp", "<<<<<<< HEAD"}) {
    CAPTURE(line);
    const Finding found = finding("#+JR_FORMAT: 1\n" + line + "\r\n");
    CHECK(found.severity == Severity::warning);
    CHECK(found.key == "bad-project-line " + line);
    CHECK(found.message == "projects.org, line 2: can't read " + line);
    CHECK_FALSE(found.fix.empty());
    CHECK(parse_registry(line + "\n- ok ::\n").projects ==
          std::vector<Project>{{.name = "ok"}});
  }
}

TEST_CASE("parse_registry reports values it can't read and keeps the rest") {
  for (const std::string value :
       {"abc123", "yes", "src/a", ":PRIVAT:", "~user/a"}) {
    CAPTURE(value);
    const std::string text =
        "- x :: :PRIVATE: " + value + ' ' + hash('a') + '\n';
    const Finding found = finding(text);
    CHECK(found.severity == Severity::warning);
    CHECK(found.key == "bad-project-value x " + value);
    CHECK(found.message ==
          "projects.org, line 1: can't read " + value + " in project x");
    CHECK_FALSE(found.fix.empty());
    CHECK(parse_registry(text).projects ==
          std::vector<Project>{
              {.name = "x", .roots = {hash('a')}, .is_private = true}});
  }
}

TEST_CASE("add_project adds a line at the end") {
  CHECK(add_project("#+JR_FORMAT: 1\n",
                    {.name = "webapp", .roots = {hash('a'), hash('b')}}) ==
        "#+JR_FORMAT: 1\n- webapp :: " + hash('a') + ' ' + hash('b') + '\n');
  CHECK(add_project(
            "",
            {.name = "My Docs", .paths = {"~/My Docs"}, .is_private = true}) ==
        "- \"My Docs\" :: :PRIVATE: ~/My Docs\n");
}

TEST_CASE("add_project keeps the file's line endings") {
  CHECK(add_project("# a\r\n", {.name = "x", .paths = {"~/x"}}) ==
        "# a\r\n- x :: ~/x\r\n");
  // The last line has no newline yet.
  CHECK(add_project("# a\r\n# b", {.name = "x", .paths = {"~/x"}}) ==
        "# a\r\n# b\r\n- x :: ~/x\r\n");
  CHECK(add_project("# a", {.name = "x", .paths = {"~/x"}}) ==
        "# a\n- x :: ~/x\n");
}

TEST_CASE("add_project writes one line for each path") {
  // A path can have spaces, so the second one needs its own line.
  const Project project = {
      .name = "x", .roots = {hash('a')}, .paths = {"~/a", "~/b"}};
  const std::string text = add_project("", project);
  CHECK(text == "- x :: " + hash('a') + " ~/a\n- x :: ~/b\n");
  CHECK(projects(text) == std::vector<Project>{project});
}

TEST_CASE("add_roots changes only the project's first line") {
  const std::string before = "# mine\r\n- other :: ~/o\n  + x ::  ";
  const std::string after = "  \r\n- x :: ~/x\nstray text";
  CHECK(add_roots(before + hash('a') + after, "x", {hash('b'), hash('c')}) ==
        before + hash('a') + ' ' + hash('b') + ' ' + hash('c') + after);
}

TEST_CASE("add_roots writes hashes in front of a path") {
  CHECK(add_roots("- x :: :PRIVATE:  ~/a b\n", "x", {hash('a')}) ==
        "- x :: :PRIVATE: " + hash('a') + "  ~/a b\n");
}

TEST_CASE("add_roots adds to a line without values") {
  CHECK(add_roots("- x ::", "x", {hash('a')}) == "- x :: " + hash('a'));
}

TEST_CASE("add_roots leaves out hashes that the project has") {
  const std::string text =
      "- x :: " + hash('a') + "\n- x :: " + hash('b') + '\n';
  CHECK(add_roots(text, "x", {hash('a'), hash('b')}) == text);
  CHECK(add_roots("- x ::\n", "x", {hash('a'), hash('a')}) ==
        "- x :: " + hash('a') + '\n');
}

TEST_CASE("add_roots returns nothing without such a project") {
  CHECK(add_roots("- x ::\n", "y", {hash('a')}) == std::nullopt);
}
