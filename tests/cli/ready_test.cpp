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

// The IDs that `ready` lists, in order. It must work, with this on stderr.
std::string ids(TestCli& cli, std::vector<std::string> args = {},
                const std::string& err = "") {
  args.insert(args.begin(), "ready");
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

// Like put(), with a planning line such as "SCHEDULED: <2026-12-20>".
void put_planned(const TestCli& cli, const std::string& id,
                 const std::string& planning) {
  put(cli, id, "TODO Title\n" + planning);
}

} // namespace

TEST_CASE("ready prints a table of TODOs, without kind and status") {
  TestCli cli;
  put(cli, "A4800000",
      "TODO [#A] Fix the login page\nDEADLINE: <2026-12-29 Tue>",
      ":PROJECT:  webapp\n:SUMMARY:  Session cookie expires\n");
  put(cli, "B7Q00000", "TODO Parser");
  const Output output = cli.run({"ready", "--proj", "all"});
  CHECK(output.err.empty());
  CHECK(output.out ==
        "items[2]{id\tpriority\tdue\tproject\ttitle\tsummary}:\n"
        "  A48\t1\t2026-12-29\twebapp\tFix the login page\tSession cookie "
        "expires\n"
        "  B7Q\t-\t-\tglobal\tParser\t-\n");
}

TEST_CASE("ready leaves out notes and finished items") {
  TestCli cli;
  put(cli, "A1000000", "A note");
  put(cli, "B1000000", "DONE Finished");
  put(cli, "C1000000", "DROPPED Never mind");
  put(cli, "D1000000", "TODO Open");
  CHECK(ids(cli) == "D10");
}

TEST_CASE("ready leaves out blocked items") {
  TestCli cli;
  put(cli, "A1000000", "TODO First");
  put(cli, "B1000000", "TODO Second", ":NEEDS:    A1000000\n");
  put(cli, "C1000000", "DONE Finished");
  put(cli, "D1000000", "DROPPED Never mind");
  put(cli, "E1000000", "TODO Free", ":NEEDS:    C1000000 D1000000\n");
  put(cli, "F1000000", "TODO Half free", ":NEEDS:    C1000000 A1000000\n");
  put(cli, "G1000000", "TODO Needs a missing item", ":NEEDS:    Z1000000\n");
  CHECK(ids(cli) == "A10 E10");
}

TEST_CASE("ready counts an item in another project as a blocker") {
  TestCli cli;
  put(cli, "A1000000", "TODO Elsewhere", ":PROJECT:  webapp\n");
  put(cli, "B1000000", "TODO Here", ":NEEDS:    A1000000\n");
  CHECK(ids(cli) == "");
}

TEST_CASE("ready counts an item it can't read as a blocker") {
  TestCli cli;
  put(cli, "A1000000", "TODO First");
  put(cli, "B1000000", "TODO Second", ":NEEDS:    A1000000\n");
  jumpring::write_file(StoreLayout(cli.store()).items / "A1000000.org",
                       "no heading\n");
  CHECK(ids(cli, {}, "warning: can't read A10; jr show says what's wrong\n") ==
        "");
}

TEST_CASE("ready leaves out items scheduled after today") {
  TestCli cli; // it's 2026-12-20, 09:12
  put_planned(cli, "A1000000", "SCHEDULED: <2026-12-19 Sat>");
  put_planned(cli, "B1000000", "SCHEDULED: <2026-12-20 Sun 18:00>");
  put_planned(cli, "C1000000", "SCHEDULED: <2026-12-21 Mon>");
  put_planned(cli, "D1000000", "DEADLINE: <2026-12-21 Mon>");
  CHECK(ids(cli) == "D10 A10 B10");
}

TEST_CASE("ready --due shows what's scheduled or due by today") {
  TestCli cli;
  put_planned(cli, "A1000000", "SCHEDULED: <2026-12-20 Sun>");
  put_planned(cli, "B1000000", "DEADLINE: <2026-12-20 Sun>");
  put_planned(cli, "C1000000", "DEADLINE: <2026-12-01 Tue>");
  put_planned(cli, "D1000000", "DEADLINE: <2026-12-21 Mon>");
  put_planned(cli, "E1000000",
              "SCHEDULED: <2026-12-19 Sat> DEADLINE: <2026-12-24 Thu>");
  put_planned(cli, "F1000000",
              "SCHEDULED: <2026-12-21 Mon> DEADLINE: <2026-12-20 Sun>");
  put(cli, "G1000000", "TODO No dates");
  CHECK(ids(cli, {"--due"}) == "C10 B10 E10 A10");
}

TEST_CASE("ready takes the scope flags and -n") {
  TestCli cli;
  put(cli, "A1000000", "TODO One", ":PROJECT:  webapp\n");
  put(cli, "B1000000", "TODO Two");
  put(cli, "C1000000", "TODO [#A] Three");
  CHECK(ids(cli) == "C10 B10");
  CHECK(ids(cli, {"--proj", "all", "--local"}) == "A10");
  CHECK(ids(cli, {"-n", "1"}, "1 of 2 shown; use -n for more\n") == "C10");
}

TEST_CASE("ready takes no other arguments") {
  TestCli cli;
  const Output output = cli.run({"ready", "webapp"});
  CHECK(output.exit_code == ExitCode::invalid);
  CHECK(output.err ==
        "error: ready takes only flags; use --proj webapp for a project, or jr "
        "show for an item\n");
}
