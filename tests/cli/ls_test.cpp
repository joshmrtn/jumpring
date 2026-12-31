#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "test_cli.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using jumpring::ExitCode;
using jumpring::Output;
using jumpring::StoreLayout;

namespace {

const char* const fields =
    "{id\tkind\tstatus\tpriority\tdue\tproject\ttitle\tsummary}:\n";

std::string header(int rows) {
  return "items[" + std::to_string(rows) + "]" + fields;
}

// The output of an `ls` that must work, with this on stderr.
std::string listed(TestCli& cli, std::vector<std::string> args = {},
                   const std::string& err = "") {
  args.insert(args.begin(), "ls");
  const Output output = cli.run(std::move(args));
  CHECK(output.err == err);
  CHECK(output.exit_code == ExitCode::success);
  return output.out;
}

// Just the IDs, in order.
std::string ids(TestCli& cli, std::vector<std::string> args = {},
                const std::string& err = "") {
  const std::string text = listed(cli, std::move(args), err);
  std::string result;
  for (std::size_t line = text.find('\n') + 1; line < text.size();
       line = text.find('\n', line) + 1) {
    const std::size_t start = line + 2;
    result += (result.empty() ? "" : " ") +
              text.substr(start, text.find('\t', line) - start);
  }
  return result;
}

std::string refusal(TestCli& cli, std::vector<std::string> args) {
  args.insert(args.begin(), "ls");
  const Output output = cli.run(std::move(args));
  CHECK(output.out.empty());
  CHECK(output.exit_code == ExitCode::invalid);
  return output.err;
}

// One item in webapp, one in docs, one in both and one in neither.
void put_projects(TestCli& cli) {
  put(cli, "A4K00000", "TODO One", ":PROJECT:  webapp\n");
  put(cli, "B7Q00000", "TODO Two", ":PROJECT:  docs\n");
  put(cli, "C2M00000", "TODO Three", ":PROJECT:  docs webapp\n");
  put(cli, "D5N00000", "TODO Four");
  jumpring::write_file(StoreLayout(cli.store()).projects,
                       "- webapp :: " + std::string(40, 'a') +
                           "\n- docs :: " + std::string(40, 'b') + "\n");
}

// Runs the next commands in a repo with this root commit.
void enter_repo(TestCli& cli, char digit) {
  const std::filesystem::path repo = cli.store().parent_path() / "repo";
  std::filesystem::create_directories(repo / ".git");
  cli.invocation.cwd = repo;
  cli.invocation.root_commits = [digit](const std::filesystem::path&) {
    return std::vector{std::string(40, digit)};
  };
}

} // namespace

TEST_CASE("ls prints a table of the open TODOs and notes") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO [#A] Fix the login page",
      ":PROJECT:  webapp\n:SUMMARY:  Session cookie expires: too early\n");
  jumpring::write_file(StoreLayout(cli.store()).items / "48200000.org",
                       "* TODO Parser\nDEADLINE: <2026-12-29 Tue 09:00 +1w>\n"
                       ":PROPERTIES:\n:JR_ID: 48200000\n"
                       ":PROJECT: docs webapp\n:END:\n");
  put(cli, "C3M00000", "gh is pinned");
  put(cli, "D4N00000", "DONE Finished");
  put(cli, "E5P00000", "DROPPED Never mind");
  put(cli, "F6Q00000", "DROPPED An old note", ":KIND:     note\n");
  CHECK(
      listed(cli, {"--proj", "all"}) ==
      header(3) +
          "  A4K\ttodo\tTODO\t1\t-\twebapp\tFix the login page\tSession cookie "
          "expires: too early\n"
          "  482\ttodo\tTODO\t-\t2026-12-29\tdocs, webapp\tParser\t-\n"
          "  C3M\tnote\t-\t-\t-\tglobal\tgh is pinned\t-\n");
}

TEST_CASE("ls prints only the header if there's nothing to list") {
  TestCli cli;
  CHECK(listed(cli) == header(0));
}

TEST_CASE("ls shows the current repo's items and the global ones") {
  TestCli cli;
  put_projects(cli);
  CHECK(ids(cli) == "D5N"); // outside a repo
  enter_repo(cli, 'a');
  CHECK(ids(cli) == "A4K C2M D5N");
  CHECK(ids(cli, {"--local"}) == "A4K C2M");
}

TEST_CASE("ls says so if the current repo has no project") {
  TestCli cli;
  put_projects(cli);
  enter_repo(cli, 'c');
  const std::string hint =
      "this repo has no project yet; jr add registers it\n";
  CHECK(ids(cli, {}, hint) == "D5N");
  CHECK(ids(cli, {"--local"}, hint) == "");
}

TEST_CASE("ls --proj shows other projects, without running git") {
  TestCli cli;
  put_projects(cli);
  enter_repo(cli, 'a');
  int git_runs = 0;
  cli.invocation.root_commits = [&](const std::filesystem::path&) {
    ++git_runs;
    return std::vector<std::string>();
  };
  CHECK(ids(cli, {"--proj", "docs"}) == "B7Q C2M D5N");
  CHECK(ids(cli, {"--proj", "docs", "--local"}) == "B7Q C2M");
  CHECK(ids(cli, {"--proj", "docs", "--proj", "webapp"}) == "A4K B7Q C2M D5N");
  CHECK(ids(cli, {"--proj", "all"}) == "A4K B7Q C2M D5N");
  CHECK(ids(cli, {"--proj", "all", "--local"}) == "A4K B7Q C2M");
  CHECK(ids(cli, {"--proj", "none"}) == "D5N");
  CHECK(git_runs == 0);
}

TEST_CASE("ls refuses a scope it can't use") {
  TestCli cli;
  put_projects(cli);
  CHECK(refusal(cli, {"--proj", "shop"}) ==
        "error: there's no project called \"shop\"; projects.org has these:\n"
        "  docs\n  webapp\n");
  CHECK(refusal(cli, {"--proj", "all", "--proj", "docs"}) ==
        "error: --proj all means every project, so it can't be used with "
        "--proj docs\n");
  CHECK(refusal(cli, {"--proj", "none", "--local"}) ==
        "error: --local leaves out the global items, and there's nothing else "
        "in --proj none\n");
  CHECK(refusal(cli, {"--local"}) ==
        "error: --local needs a repo, or a project from --proj\n");
}

TEST_CASE("ls sorts the items") {
  TestCli cli;
  put(cli, "A1000000", "A note");
  put(cli, "B1000000", "TODO [#C] Low");
  put(cli, "C1000000", "TODO [#A] High");
  CHECK(ids(cli) == "C10 B10 A10");
}

TEST_CASE("ls filters by status and kind") {
  TestCli cli;
  put(cli, "A1000000", "TODO Open");
  put(cli, "B1000000", "A note");
  put(cli, "C1000000", "DONE Finished");
  put(cli, "D1000000", "DROPPED Never mind");
  put(cli, "E1000000", "DROPPED An old note", ":KIND:     note\n");
  CHECK(ids(cli) == "A10 B10");
  CHECK(ids(cli, {"--open"}) == "A10");
  CHECK(ids(cli, {"--notes"}) == "B10");
  CHECK(ids(cli, {"--done"}) == "C10");
  CHECK(ids(cli, {"--dropped"}) == "D10 E10");
  CHECK(ids(cli, {"--all"}) == "A10 B10 C10 D10 E10");
}

TEST_CASE("ls takes one status filter at a time") {
  TestCli cli;
  CHECK(refusal(cli, {"--done", "--open"}) ==
        "error: --open and --done can't be used together; --all shows "
        "everything\n");
  CHECK(refusal(cli, {"--all", "--notes"}) ==
        "error: --notes and --all can't be used together; --all shows "
        "everything\n");
}

TEST_CASE("ls -p shows the TODOs with that priority") {
  TestCli cli;
  put(cli, "A1000000", "TODO [#A] High");
  put(cli, "B1000000", "TODO [#B] Medium");
  put(cli, "C1000000", "TODO None");
  put(cli, "D1000000", "TODO [#C] Low");
  put(cli, "E1000000", "A note");
  put(cli, "F1000000", "DONE [#A] Finished");
  CHECK(ids(cli, {"-p", "1"}) == "A10");
  // As in org, no priority is the same as [#B].
  CHECK(ids(cli, {"-p", "2"}) == "B10 C10");
  CHECK(ids(cli, {"-p", "3"}) == "D10");
  CHECK(ids(cli, {"-p", "1", "--all"}) == "A10 F10");
  CHECK(ids(cli, {"-p", "2", "--notes"}) == "");
  CHECK(refusal(cli, {"-p", "4"}) ==
        "error: -p must be 1, 2 or 3 (1 is the highest)\n");
}

TEST_CASE("ls shows 20 items, and says so if there are more") {
  TestCli cli;
  for (char c = 'A'; c <= 'H'; ++c) {
    for (const char* digits : {"10", "20", "30"}) {
      put(cli, c + std::string(digits) + "00000", "TODO Title");
    }
  }
  CHECK(listed(cli, {}, "20 of 24 shown; use -n for more\n")
            .starts_with(header(20)));
  CHECK(ids(cli, {"-n", "2"}, "2 of 24 shown; use -n for more\n") == "A10 A20");
  CHECK(listed(cli, {"-n", "24"}).starts_with(header(24)));
  CHECK(listed(cli, {"-n", "1000"}).starts_with(header(24)));
}

TEST_CASE("lists cut off long titles and summaries, but show doesn't") {
  TestCli cli;
  const std::string fits(200, 'a');
  const std::string cut = std::string(199, 'b') + "\xE2\x80\xA6";
  const std::string too_long(201, 'b');
  put(cli, "A4K00000", "TODO " + fits, ":SUMMARY:  " + too_long + "\n");
  put(cli, "B7Q00000", "TODO " + too_long, ":SUMMARY:  " + fits + "\n");
  for (const std::vector<std::string>& args :
       {std::vector<std::string>{"ls"}, {"ready"}, {}}) {
    const std::string list = cli.run(args).out;
    CAPTURE(list);
    CHECK(list.find("\t" + fits + "\t" + cut + "\n") != std::string::npos);
    CHECK(list.find("\t" + cut + "\t" + fits + "\n") != std::string::npos);
  }
  CHECK(cli.run({"show", "A4K"}).out.find(too_long) != std::string::npos);
  CHECK(cli.run({"show", "B7Q"}).out.find(too_long) != std::string::npos);
}

TEST_CASE("ls refuses a bad -n") {
  TestCli cli;
  for (const std::string n :
       {"0", "-1", "+1", "x", "2x", "", "1.5", "99999999999999999999999"}) {
    CAPTURE(n);
    CHECK(refusal(cli, {"-n", n}) ==
          "error: -n must be a number from 1 up: how many items to show\n");
  }
}

TEST_CASE("ls takes no other arguments") {
  TestCli cli;
  CHECK(refusal(cli, {"webapp"}) ==
        "error: ls takes only flags; use --proj webapp for a project, or jr "
        "show for an item\n");
}

TEST_CASE("ls says which files it can't read") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  put(cli, "B7Q00000", "TODO Two");
  put(cli, "C2M00000", "TODO Three");
  const std::filesystem::path items = StoreLayout(cli.store()).items;
  jumpring::write_file(items / "B7Q00000.org", "no heading\n");
  jumpring::write_file(items / "C2M00000.org", "no heading\n");
  CHECK(ids(cli, {},
            "warning: can't read B7Q, C2M; jr show says what's wrong\n") ==
        "A4K");
}

TEST_CASE("ls says which items have damaged properties") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One", ":PROJECT:  \"webapp\n");
  put(cli, "B7Q00000", "TODO Two");
  // Even if the item isn't in the list: that may be why.
  const std::string warning =
      "warning: problems in A4K; jr show says what's wrong\n";
  CHECK(ids(cli, {}, warning) == "A4K B7Q");
  CHECK(ids(cli, {"--proj", "all", "--local"}, warning) == "");
}

TEST_CASE("ls says so if the repo's project may be on a line it can't read") {
  TestCli cli;
  put_projects(cli);
  enter_repo(cli, 'a');
  jumpring::write_file(StoreLayout(cli.store()).projects,
                       "- webapp : " + std::string(40, 'a') + "\n");
  const Output output = cli.run({"ls"});
  CHECK(output.exit_code == ExitCode::success);
  // It doesn't suggest jr add, which would register the repo twice.
  CHECK(output.err.starts_with(
      "found no project for this repo, but projects.org has lines that can't "
      "be read\nwarning: projects.org, line 1: can't read - webapp : aaa"));
}

TEST_CASE("add doesn't call a project global") {
  TestCli cli;
  enter_repo(cli, 'a');
  cli.invocation.args = {"add", "Title", "--proj", "global"};
  const Output output = jumpring::run(cli.invocation);
  CHECK(output.exit_code == ExitCode::invalid);
  CHECK(output.err ==
        "error: a project can't be called \"global\": that's what "
        "lists call items without a project\n");
}
