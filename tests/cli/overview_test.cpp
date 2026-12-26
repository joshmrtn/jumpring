#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "test_cli.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

using jumpring::ExitCode;
using jumpring::Output;
using jumpring::StoreLayout;

namespace {

std::string first_line(const std::string& text) {
  return text.substr(0, text.find('\n'));
}

// Starts jr in a repo that projects.org knows as webapp.
void enter_webapp(TestCli& cli) {
  const std::filesystem::path repo = cli.invocation.cwd / "webapp";
  std::filesystem::create_directories(repo / ".git");
  std::filesystem::create_directories(cli.store());
  const std::string root(40, 'a');
  jumpring::write_file(StoreLayout(cli.store()).projects,
                       "- webapp :: " + root + "\n");
  cli.invocation.cwd = repo;
  cli.invocation.root_commits = [root](const std::filesystem::path&) {
    return std::vector<std::string>{root};
  };
}

} // namespace

TEST_CASE("jr alone prints counts, then what's ready") {
  TestCli cli; // it's 2026-12-20
  enter_webapp(cli);
  put(cli, "A1000000", "TODO [#A] Fix the login page",
      ":PROJECT:  webapp\n:SUMMARY:  Session cookie expires\n");
  put(cli, "B1000000", "TODO Global");
  put(cli, "C1000000", "TODO Blocked", ":NEEDS:    A1000000\n");
  put(cli, "D1000000", "TODO Later\nSCHEDULED: <2026-12-21 Mon>");
  put(cli, "E1000000", "A note", ":PROJECT:  webapp\n");
  put(cli, "F1000000", "Another note");
  put(cli, "G1000000", "DONE Finished");
  put(cli, "H1000000", "DROPPED Never mind");
  put(cli, "J1000000", "TODO Elsewhere", ":PROJECT:  shop\n");
  const Output output = cli.run({});
  CHECK(output.err.empty());
  CHECK(output.out ==
        "webapp + global: 2 ready, 1 blocked, 1 scheduled for later, 2 notes\n"
        "items[2]{id\tpriority\tdue\tproject\ttitle\tsummary}:\n"
        "  A10\t1\t-\twebapp\tFix the login page\tSession cookie expires\n"
        "  B10\t-\t-\tglobal\tGlobal\t-\n");
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("jr alone works in an empty store, outside a repo") {
  TestCli cli;
  const Output output = cli.run({});
  CHECK(output.err.empty());
  CHECK(output.out ==
        "global: 0 ready, 0 blocked, 0 scheduled for later, 0 notes\n"
        "items[0]{id\tpriority\tdue\tproject\ttitle\tsummary}:\n");
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("jr alone counts an item that's blocked and scheduled as blocked") {
  TestCli cli;
  put(cli, "A1000000", "TODO First");
  put(cli, "B1000000", "TODO Second\nSCHEDULED: <2026-12-21 Mon>",
      ":NEEDS:    A1000000\n");
  put(cli, "C1000000", "A note");
  CHECK(first_line(cli.run({}).out) ==
        "global: 1 ready, 1 blocked, 0 scheduled for later, 1 note");
}

TEST_CASE("jr alone shows the first ten and counts them all") {
  TestCli cli;
  for (const char letter : std::string("ABCDEFGHJKM")) {
    put(cli, letter + std::string("1000000"), "TODO Title");
  }
  const Output output = cli.run({});
  CHECK(first_line(output.out) ==
        "global: 11 ready, 0 blocked, 0 scheduled for later, 0 notes");
  CHECK(std::ranges::count(output.out, '\n') == 12);
  CHECK(output.err == "10 of 11 shown; use jr ready -n for more\n");
}

TEST_CASE("jr alone says if the repo has no project yet") {
  TestCli cli;
  enter_webapp(cli);
  jumpring::write_file(StoreLayout(cli.store()).projects, "");
  const Output output = cli.run({});
  CHECK(output.err == "this repo has no project yet; jr add registers it\n");
  CHECK(first_line(output.out) ==
        "global: 0 ready, 0 blocked, 0 scheduled for later, 0 notes");
}
