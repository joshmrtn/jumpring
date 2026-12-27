#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "test_cli.hpp"

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

using jumpring::ExitCode;
using jumpring::Output;
using jumpring::StoreLayout;

namespace {

// Writes projects.org by hand.
void put_projects(const TestCli& cli, const std::string& text) {
  std::filesystem::create_directories(cli.store());
  jumpring::write_file(StoreLayout(cli.store()).projects, text);
}

// The last line, below the findings.
std::string totals(const TestCli& cli, const std::string& counts) {
  return counts + "; projects.org and items/ are in " + cli.store().string() +
         "\n";
}

} // namespace

TEST_CASE("check says so when nothing is wrong") {
  TestCli cli;
  Output output = cli.run({"check"});
  CHECK(output.out == "no problems in 0 items\n");
  CHECK(output.exit_code == ExitCode::success);

  put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  output = cli.run({"check"});
  CHECK(output.out == "no problems in 2 items\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("check reports errors before warnings, each with its fix") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it",
      ":SUMMARY:  One\n:SUMMARY:  Two\n:NEEDS:    B7QM2D9X\n");
  put(cli, "C2MZZZZZ", "TODO [#Z] Pick a name");
  const Output output = cli.run({"check"});
  CHECK(output.out ==
        "error: A48K7QZ2: needs B7QM2D9X, which doesn't exist\n"
        "    run: jr dep A48K7QZ2 rm B7QM2D9X\n"
        "error: C2MZZZZZ: line 2: can't read priority [#Z]\n"
        "    use [#A], [#B] or [#C]\n"
        "warning: A48K7QZ2: line 6: ignoring repeated SUMMARY Two\n"
        "    keep only one SUMMARY\n" +
            totals(cli, "2 errors, 1 warning"));
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("check succeeds if there are only warnings") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "DROPPED Set up mail");
  const Output output = cli.run({"check"});
  CHECK(output.out == "warning: A48K7QZ2: needs B7QM2D9X, which is dropped\n"
                      "    run: jr dep A48K7QZ2 rm B7QM2D9X\n" +
                          totals(cli, "1 warning"));
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("check shows a cycle once, but the same problem of two items twice") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    A48K7QZ2\n");
  put(cli, "C2MZZZZZ", "TODO [#Z] Pick a name");
  put(cli, "D3NZZZZZ", "TODO [#Z] Pick a color");
  CHECK(cli.run({"check"}).out ==
        "error: C2MZZZZZ: line 2: can't read priority [#Z]\n"
        "    use [#A], [#B] or [#C]\n"
        "error: D3NZZZZZ: line 2: can't read priority [#Z]\n"
        "    use [#A], [#B] or [#C]\n"
        "error: cycle: A48K7QZ2 -> B7QM2D9X -> A48K7QZ2\n"
        "    run one of: jr dep A48K7QZ2 rm B7QM2D9X, "
        "jr dep B7QM2D9X rm A48K7QZ2\n" +
            totals(cli, "3 errors"));
}

TEST_CASE("check reports files that can't be read as items") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  const std::filesystem::path items = StoreLayout(cli.store()).items;
  jumpring::write_file(items / "B7QM2D9X.org", "no heading here\n");
  jumpring::write_file(items / "c2mzzzzz.org", "");
  jumpring::write_file(items / "copy of A48.org", "");
  const Output output = cli.run({"check"});
  // Not that A48 needs a missing item: B7Q is there, whatever is in it.
  CHECK(output.out ==
        "error: B7QM2D9X: line 1: no top-level heading\n"
        "    start the item with a line like: * TODO Title\n"
        "error: C2MZZZZZ: the file name c2mzzzzz.org isn't an ID in upper "
        "case\n"
        "    rename it to C2MZZZZZ.org\n"
        "error: the file name copy of A48.org isn't an ID in upper case\n"
        "    rename it to the JR_ID in the file, or delete it if it's a "
        "copy\n" +
            totals(cli, "3 errors"));
  CHECK(std::filesystem::exists(items / "copy of A48.org"));
}

TEST_CASE("check reads files that the index says haven't changed") {
  TestCli cli;
  const std::string text = put(cli, "A48K7QZ2", "TODO [#A] Ship it");
  const std::filesystem::path file =
      StoreLayout(cli.store()).items / "A48K7QZ2.org";
  const auto time =
      std::filesystem::last_write_time(file) - std::chrono::hours(1);
  std::filesystem::last_write_time(file, time);
  cli.invocation.now = std::chrono::system_clock::now();
  cli.run({"ls"}); // puts it in the index

  std::string damaged = text;
  damaged.replace(damaged.find("[#A]"), 4, "[#Z]");
  jumpring::write_file(file, damaged);
  std::filesystem::last_write_time(file, time);
  REQUIRE(cli.run({"ls"}).err.empty());
  CHECK(cli.run({"check"}).exit_code == ExitCode::invalid);
}

TEST_CASE("check changes no item file") {
  TestCli cli;
  const std::string text =
      put(cli, "A48K7QZ2", "TODO [#Z] Ship it", ":NEEDS:    A48K7QZ2 x\n");
  cli.run({"check"});
  CHECK(jumpring::read_file(StoreLayout(cli.store()).items / "A48K7QZ2.org") ==
        text);
}

TEST_CASE("the commands that check names repair the item") {
  // What's wrong, and the command from the fix that repairs it.
  struct Case {
    std::string heading; // and the planning line
    std::string properties;
    std::vector<std::string> repair;
  };
  const std::vector<Case> cases = {
      {.heading = "TODO",
       .properties = "",
       .repair = {"edit", "A48K7QZ2", "-t", "TITLE"}},
      {.heading = "TODO ",
       .properties = "",
       .repair = {"edit", "A48K7QZ2", "-t", "TITLE"}},
      {.heading = "TODO Ship it",
       .properties = ":KIND:     note\n",
       .repair = {"edit", "A48K7QZ2", "--note"}},
      {.heading = "TODO Ship it",
       .properties = ":KIND:     note\n",
       .repair = {"edit", "A48K7QZ2", "--todo"}},
      {.heading = "DONE Ship it",
       .properties = ":KIND:     note\n",
       .repair = {"edit", "A48K7QZ2", "--note"}},
      {.heading = "DONE Ship it",
       .properties = ":KIND:     note\n",
       .repair = {"edit", "A48K7QZ2", "--todo"}},
      {.heading = "Ship it",
       .properties = ":KIND:     note\n:NEEDS:    A48K7QZ2\n",
       .repair = {"dep", "A48K7QZ2", "rm", "A48K7QZ2"}},
      {.heading = "TODO Ship it\nDEADLINE: <soon>",
       .properties = "",
       .repair = {"edit", "A48K7QZ2", "--due", "none"}},
      {.heading = "TODO Ship it\nSCHEDULED: <2026-12-22 Tue> SCHEDULED: soon",
       .properties = "",
       .repair = {"edit", "A48K7QZ2", "--sched", "none"}},
      {.heading = "TODO Ship it",
       .properties = ":NEEDS:    oops\n",
       .repair = {"edit", "A48K7QZ2", "--needs", "none"}},
  };
  for (const Case& test : cases) {
    CAPTURE(test.heading);
    CAPTURE(test.properties);
    TestCli cli;
    put(cli, "A48K7QZ2", test.heading, test.properties);
    const Output before = cli.run({"check"});
    CHECK(before.exit_code == ExitCode::invalid);
    std::string command = "jr";
    for (const std::string& word : test.repair) {
      command += " " + word;
    }
    CAPTURE(command);
    CHECK(before.out.find(command) != std::string::npos);
    CHECK(cli.run(test.repair).exit_code == ExitCode::success);
    CHECK(cli.run({"check"}).out == "no problems in 1 item\n");
  }
}

TEST_CASE("check has cosmetic notes, below the errors and warnings") {
  TestCli cli;
  put(cli, "A48K7QZ2", "A note");
  put(cli, "B7QM2D9X", "TODO [#A]  Set up mail", ":NEEDS:    C2MZZZZZ\n");
  put(cli, "C2MZZZZZ", "DROPPED Pick a name");
  const Output output = cli.run({"check"});
  CHECK(output.out ==
        "warning: B7QM2D9X: needs C2MZZZZZ, which is dropped\n"
        "    run: jr dep B7QM2D9X rm C2MZZZZZ\n"
        "cosmetic note: A48K7QZ2: has no :KIND: note\n"
        "    add it to the properties, so that this stays a note if it's "
        "dropped in an editor\n"
        "cosmetic note: B7QM2D9X: line 2: not in jr's layout\n"
        "    harmless; jr writes it like this: * TODO [#A] Set up mail\n" +
            totals(cli, "1 warning, 2 cosmetic notes"));
  CHECK(output.exit_code == ExitCode::success);
  // They're for check only.
  CHECK(cli.run({"ls"}).err.empty());
}

TEST_CASE("check has no notes on files that only jr has changed") {
  TestCli cli;
  const std::string a = cli.run({"add", "First", "--global"}).out.substr(0, 3);
  cli.invocation.seed = 2;
  const std::string b =
      cli.run({"add", "Second", "--note", "--global"}).out.substr(0, 3);
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{
           {"edit", a, "--due", "+3d"},
           {"edit", a, "--sched", "+1d"},
           {"edit", a, "-s", "Summary", "-d", "Text\n\n** More"},
           {"edit", b, "--todo", "-s", "Summary"},
           {"dep", a, "needs", b},
           {"done", b},
           {"done", a},
           {"reopen", a},
           {"drop", a},
           {"reopen", b},
           {"edit", b, "-p", "1"}}) {
    CAPTURE(args[0]);
    CHECK(cli.run(args).exit_code == ExitCode::success);
    CHECK(cli.run({"check"}).out.find("cosmetic") == std::string::npos);
  }
  // This puts :KIND: below the summary.
  CHECK(cli.run({"dep", a, "rm", b}).exit_code == ExitCode::success);
  CHECK(cli.run({"edit", b, "--note"}).exit_code == ExitCode::success);
  CHECK(cli.run({"check"}).out == "no problems in 2 items\n");
}

TEST_CASE("check reports what it can't read in projects.org") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO [#Z] Ship it");
  const std::string projects = "- webapp : abc\n";
  put_projects(cli, projects);
  const Output output = cli.run({"check"});
  CHECK(output.out ==
        "error: A48K7QZ2: line 2: can't read priority [#Z]\n"
        "    use [#A], [#B] or [#C]\n"
        "warning: projects.org, line 1: can't read - webapp : abc\n"
        "    write it like \"- NAME :: HASH\", with quotes around a name that "
        "has spaces, or start it with # if it's a comment\n" +
            totals(cli, "1 error, 1 warning"));
  CHECK(jumpring::read_file(StoreLayout(cli.store()).projects) == projects);
}

TEST_CASE("check reports a project that projects.org doesn't have once") {
  TestCli cli;
  put_projects(cli, "- infra ::\n");
  put(cli, "A48K7QZ2", "TODO Ship it", ":PROJECT:  webapp infra\n");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":PROJECT:  webapp\n");
  const Output output = cli.run({"check"});
  CHECK(output.out ==
        "warning: project webapp isn't in projects.org, but has items: "
        "A48K7QZ2, B7QM2D9X\n"
        "    if it was renamed in projects.org, change the name back, or move "
        "each item with: jr edit ID --proj NAME (repeat --proj to keep it in "
        "several); if its line is gone, add one like \"- webapp :: HASH\", "
        "with the repo's root commit\n" +
            totals(cli, "1 warning"));
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("check still checks the items if it can't read projects.org") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO [#Z] Ship it", ":PROJECT:  webapp\n");
  // There, but not a file that can be read.
  std::filesystem::create_directory(StoreLayout(cli.store()).projects);
  const Output output = cli.run({"check"});
  CHECK(output.out.find("A48K7QZ2: line 2: can't read priority") !=
        std::string::npos);
  CHECK(output.out.find("projects.org's permissions") != std::string::npos);
  // Whether webapp is in there isn't known.
  CHECK(output.out.find("project webapp") == std::string::npos);
  CHECK(output.out.find(totals(cli, "2 errors")) != std::string::npos);
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("check has a note on a project without items") {
  TestCli cli;
  put_projects(cli, "- webapp ::\n- infra ::\n");
  put(cli, "A48K7QZ2", "TODO Ship it", ":PROJECT:  infra\n");
  const Output output = cli.run({"check"});
  CHECK(output.out ==
        "cosmetic note: project webapp has no items\n"
        "    harmless; if it was added by mistake, delete its line in "
        "projects.org\n" +
            totals(cli, "1 cosmetic note"));
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("check has no note on a project if an item file has problems") {
  // The project could be in the part that can't be read.
  TestCli cli;
  put_projects(cli, "- webapp ::\n- infra ::\n");
  put(cli, "A48K7QZ2", "TODO Ship it", ":PROJECT:  infra\n:PROJECT:  webapp\n");
  CHECK(cli.run({"check"}).out.find("has no items") == std::string::npos);

  jumpring::write_file(StoreLayout(cli.store()).items / "A48K7QZ2.org",
                       "no heading here\n");
  CHECK(cli.run({"check"}).out.find("has no items") == std::string::npos);
}

TEST_CASE("check takes no arguments") {
  TestCli cli;
  const Output output = cli.run({"check", "A48"});
  CHECK(output.exit_code == ExitCode::invalid);
  CHECK(output.err == "error: check takes no arguments: it always looks at "
                      "the whole store; for one item, use jr show\n");
}
