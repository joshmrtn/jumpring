#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "test_cli.hpp"

#include <string>
#include <utility>
#include <vector>

using jumpring::ExitCode;
using jumpring::Output;
using jumpring::StoreLayout;

namespace {

// The IDs that `find` lists, in order. It must work, with this on stderr.
std::string ids(TestCli& cli, std::vector<std::string> args,
                const std::string& err = "") {
  args.insert(args.begin(), "find");
  const Output output = cli.run(std::move(args));
  CHECK(output.err == err);
  CHECK(output.exit_code == ExitCode::success);
  std::string result;
  for (std::size_t line = output.out.find('\n') + 1; line < output.out.size();
       line = output.out.find('\n', line) + 1) {
    const std::size_t start = line + 2;
    result += (result.empty() ? "" : " ") +
              output.out.substr(start, output.out.find('\t', line) - start);
  }
  return result;
}

std::string refusal(TestCli& cli, std::vector<std::string> args) {
  args.insert(args.begin(), "find");
  const Output output = cli.run(std::move(args));
  CHECK(output.out.empty());
  CHECK(output.exit_code == ExitCode::invalid);
  return output.err;
}

// Like put(), with text below the properties.
void put_text(const TestCli& cli, const std::string& id,
              const std::string& heading, const std::string& text) {
  const std::string start = put(cli, id, heading);
  jumpring::write_file(StoreLayout(cli.store()).items / (id + ".org"),
                       start + text);
}

} // namespace

TEST_CASE("find prints the same table as ls") {
  TestCli cli;
  put(cli, "A4K00000", "TODO [#A] Fix the login page",
      ":PROJECT:  webapp\n:SUMMARY:  Session cookie expires\n");
  put(cli, "B7Q00000", "TODO Parser");
  const Output output = cli.run({"find", "login", "--proj", "all"});
  CHECK(output.err.empty());
  CHECK(output.out == "items[1]{id\tkind\tstatus\tpriority\tdue\tproject\ttitle"
                      "\tsummary}:\n"
                      "  A4K\ttodo\tTODO\t1\t-\twebapp\tFix the login page\t"
                      "Session cookie expires\n");
}

TEST_CASE("find looks in descriptions and comments, on every run") {
  TestCli cli;
  put_text(cli, "A1000000", "TODO One", "The defender scans it.\n");
  put_text(cli, "B1000000", "TODO Two",
           "** Comments\n*** [2026-12-20 Sun 09:00]\nDefender again\n");
  put(cli, "C1000000", "TODO Three");
  CHECK(ids(cli, {"defender"}) == "A10 B10");
  // The index, which has neither, is there now.
  CHECK(cli.run({"ls"}).exit_code == ExitCode::success);
  CHECK(ids(cli, {"defender"}) == "A10 B10");
}

TEST_CASE("find needs every argument, and takes one with spaces as a phrase") {
  TestCli cli;
  put(cli, "A1000000", "TODO The write lock");
  put(cli, "B1000000", "TODO Lock the door, write it down");
  CHECK(ids(cli, {"write", "lock"}) == "A10 B10");
  CHECK(ids(cli, {"write lock"}) == "A10");
  CHECK(ids(cli, {"write", "window"}) == "");
}

TEST_CASE("find shows finished items too, below the open ones") {
  TestCli cli;
  put(cli, "A1000000", "DONE Parser one");
  put(cli, "B1000000", "DROPPED Parser two");
  put(cli, "C1000000", "Parser note", ":KIND:     note\n");
  put(cli, "D1000000", "TODO Parser three");
  CHECK(ids(cli, {"parser"}) == "D10 C10 A10 B10");
}

TEST_CASE("find takes the scope flags and -n") {
  TestCli cli;
  put(cli, "A1000000", "TODO Parser one", ":PROJECT:  webapp\n");
  put(cli, "B1000000", "TODO Parser two");
  put(cli, "C1000000", "TODO [#A] Parser three");
  CHECK(ids(cli, {"parser"}) == "C10 B10");
  CHECK(ids(cli, {"parser", "--proj", "all", "--local"}) == "A10");
  CHECK(ids(cli, {"-n", "1", "parser"}, "1 of 2 shown; use -n for more\n") ==
        "C10");
}

TEST_CASE("find says which files it can't read") {
  TestCli cli;
  put(cli, "A1000000", "TODO Parser");
  put(cli, "B1000000", "TODO Parser");
  jumpring::write_file(StoreLayout(cli.store()).items / "B1000000.org",
                       "parser\n");
  CHECK(ids(cli, {"parser"},
            "warning: can't read B10; jr show says what's wrong\n") == "A10");
}

TEST_CASE("find says nothing about a file's layout") {
  TestCli cli;
  put(cli, "A1000000", "TODO    Parser");
  CHECK(ids(cli, {"parser"}) == "A10");
}

TEST_CASE("find needs a text") {
  TestCli cli;
  const std::string error =
      "error: find needs a text to look for, such as jr find \"write lock\"\n";
  CHECK(refusal(cli, {}) == error);
  CHECK(refusal(cli, {""}) == error);
  CHECK(refusal(cli, {"parser", " \t"}) == error);
}
