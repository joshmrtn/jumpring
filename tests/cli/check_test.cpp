#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"
#include "test_cli.hpp"

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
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

std::string hash(char digit) { return std::string().append(40, digit); }

// Starts in the repo ~/repo, where git gives `roots`. jr remembers that they
// were `last_roots` before, unless that's empty.
void enter_repo(TestCli& cli,
                const std::optional<std::vector<std::string>>& roots,
                const std::vector<std::string>& last_roots = {}) {
  cli.invocation.home = cli.invocation.cwd;
  cli.invocation.cwd /= "repo";
  std::filesystem::create_directories(cli.invocation.cwd / ".git");
  cli.invocation.root_commits = [roots](const std::filesystem::path&) {
    return roots;
  };
  if (!last_roots.empty()) {
    const StoreLayout store(cli.store());
    std::filesystem::create_directories(store.paths.parent_path());
    jumpring::remember_repo(store,
                            {.path = cli.invocation.cwd, .roots = last_roots});
  }
}

} // namespace

TEST_CASE("check says so when nothing is wrong") {
  TestCli cli;
  Output output = cli.run({"check"});
  CHECK(output.out == "no problems in 0 items\n");
  CHECK(output.exit_code == ExitCode::success);

  put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  output = cli.run({"check"});
  CHECK(output.out == "no problems in 2 items\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("check reports errors before warnings, each with its fix") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":SUMMARY:  One\n:SUMMARY:  Two\n:NEEDS:    B7QM2D9X\n");
  put(cli, "C2MZZZZZ", "TODO [#Z] Pick a name");
  const Output output = cli.run({"check"});
  CHECK(output.out ==
        "error: A4K7QZ2M: needs B7QM2D9X, which doesn't exist\n"
        "    run: jr dep A4K7QZ2M rm B7QM2D9X\n"
        "error: C2MZZZZZ: line 2: can't read priority [#Z]\n"
        "    use [#A], [#B] or [#C]\n"
        "warning: A4K7QZ2M: line 6: ignoring repeated SUMMARY Two\n"
        "    keep only one SUMMARY\n" +
            totals(cli, "2 errors, 1 warning"));
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("check succeeds if there are only warnings") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "DROPPED Set up mail");
  const Output output = cli.run({"check"});
  CHECK(output.out == "warning: A4K7QZ2M: needs B7QM2D9X, which is dropped\n"
                      "    run: jr dep A4K7QZ2M rm B7QM2D9X\n" +
                          totals(cli, "1 warning"));
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("check shows a cycle once, but the same problem of two items twice") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    A4K7QZ2M\n");
  put(cli, "C2MZZZZZ", "TODO [#Z] Pick a name");
  put(cli, "D3NZZZZZ", "TODO [#Z] Pick a color");
  CHECK(cli.run({"check"}).out ==
        "error: C2MZZZZZ: line 2: can't read priority [#Z]\n"
        "    use [#A], [#B] or [#C]\n"
        "error: D3NZZZZZ: line 2: can't read priority [#Z]\n"
        "    use [#A], [#B] or [#C]\n"
        "error: cycle: A4K7QZ2M -> B7QM2D9X -> A4K7QZ2M\n"
        "    run one of: jr dep A4K7QZ2M rm B7QM2D9X, "
        "jr dep B7QM2D9X rm A4K7QZ2M\n" +
            totals(cli, "3 errors"));
}

TEST_CASE("check reports files that can't be read as items") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  const std::filesystem::path items = StoreLayout(cli.store()).items;
  jumpring::write_file(items / "B7QM2D9X.org", "no heading here\n");
  jumpring::write_file(items / "c2mzzzzz.org", "");
  jumpring::write_file(items / "copy of A4K.org", "");
  const Output output = cli.run({"check"});
  // Not that A4K needs a missing item: B7Q is there, whatever is in it.
  CHECK(output.out ==
        "error: B7QM2D9X: line 1: no top-level heading\n"
        "    start the item with a line like: * TODO Title\n"
        "error: C2MZZZZZ: the file name c2mzzzzz.org isn't an ID in upper "
        "case\n"
        "    rename it to C2MZZZZZ.org\n"
        "error: the file name copy of A4K.org isn't an ID in upper case\n"
        "    rename it to the JR_ID in the file, or delete it if it's a "
        "copy\n" +
            totals(cli, "3 errors"));
  CHECK(std::filesystem::exists(items / "copy of A4K.org"));
}

TEST_CASE("check reads files that the index says haven't changed") {
  TestCli cli;
  const std::string text = put(cli, "A4K7QZ2M", "TODO [#A] Ship it");
  const std::filesystem::path file =
      StoreLayout(cli.store()).items / "A4K7QZ2M.org";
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
      put(cli, "A4K7QZ2M", "TODO [#Z] Ship it", ":NEEDS:    A4K7QZ2M x\n");
  cli.run({"check"});
  CHECK(jumpring::read_file(StoreLayout(cli.store()).items / "A4K7QZ2M.org") ==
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
       .repair = {"edit", "A4K7QZ2M", "-t", "TITLE"}},
      {.heading = "TODO ",
       .properties = "",
       .repair = {"edit", "A4K7QZ2M", "-t", "TITLE"}},
      {.heading = "TODO Ship it",
       .properties = ":KIND:     note\n",
       .repair = {"edit", "A4K7QZ2M", "--note"}},
      {.heading = "TODO Ship it",
       .properties = ":KIND:     note\n",
       .repair = {"edit", "A4K7QZ2M", "--todo"}},
      {.heading = "DONE Ship it",
       .properties = ":KIND:     note\n",
       .repair = {"edit", "A4K7QZ2M", "--note"}},
      {.heading = "DONE Ship it",
       .properties = ":KIND:     note\n",
       .repair = {"edit", "A4K7QZ2M", "--todo"}},
      {.heading = "Ship it",
       .properties = ":KIND:     note\n:NEEDS:    A4K7QZ2M\n",
       .repair = {"dep", "A4K7QZ2M", "rm", "A4K7QZ2M"}},
      {.heading = "TODO Ship it\nDEADLINE: <soon>",
       .properties = "",
       .repair = {"edit", "A4K7QZ2M", "--due", "none"}},
      {.heading = "TODO Ship it\nSCHEDULED: <2026-12-22 Tue> SCHEDULED: soon",
       .properties = "",
       .repair = {"edit", "A4K7QZ2M", "--sched", "none"}},
      {.heading = "TODO Ship it",
       .properties = ":NEEDS:    oops\n",
       .repair = {"edit", "A4K7QZ2M", "--needs", "none"}},
  };
  for (const Case& test : cases) {
    CAPTURE(test.heading);
    CAPTURE(test.properties);
    TestCli cli;
    put(cli, "A4K7QZ2M", test.heading, test.properties);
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
  put(cli, "A4K7QZ2M", "A note");
  put(cli, "B7QM2D9X", "TODO [#A]  Set up mail", ":NEEDS:    C2MZZZZZ\n");
  put(cli, "C2MZZZZZ", "DROPPED Pick a name");
  const Output output = cli.run({"check"});
  CHECK(output.out ==
        "warning: B7QM2D9X: needs C2MZZZZZ, which is dropped\n"
        "    run: jr dep B7QM2D9X rm C2MZZZZZ\n"
        "cosmetic note: A4K7QZ2M: has no :KIND: note\n"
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
  put(cli, "A4K7QZ2M", "TODO [#Z] Ship it");
  const std::string projects = "- webapp : abc\n";
  put_projects(cli, projects);
  const Output output = cli.run({"check"});
  CHECK(output.out ==
        "error: A4K7QZ2M: line 2: can't read priority [#Z]\n"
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
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  webapp infra\n");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":PROJECT:  webapp\n");
  const Output output = cli.run({"check"});
  CHECK(output.out ==
        "warning: project webapp isn't in projects.org, but has items: "
        "A4K7QZ2M, B7QM2D9X\n"
        "    if it was renamed in projects.org, change the name back, or move "
        "each item with: jr edit ID --proj NAME (repeat --proj to keep it in "
        "several); if its line is gone, add one like \"- webapp :: HASH\", "
        "with the repo's root commit\n" +
            totals(cli, "1 warning"));
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("check warns about attached paths that don't exist") {
  TestCli cli;
  const std::filesystem::path repo =
      put_repo(cli, "webapp", 'a', {"src/main.cpp", "docs/"});
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n"
      ":FILES:    src/main.cpp src/old.cpp docs/ src/main.cpp/\n");
  const std::string fix =
      "    run: jr edit A4K7QZ2M --file PATH, with a --file for each path to "
      "keep, or: jr edit A4K7QZ2M --file none; harmless if it's on a branch "
      "that isn't checked out\n";
  const Output output = cli.run({"check"});
  CHECK(output.out == "warning: A4K7QZ2M: attached path src/old.cpp isn't in " +
                          repo.generic_string() + "\n" + fix +
                          "warning: A4K7QZ2M: attached path src/main.cpp/ "
                          "isn't a directory in " +
                          repo.generic_string() + "\n" + fix +
                          totals(cli, "2 warnings"));
  CHECK(output.exit_code == ExitCode::success);

  // The fix works.
  CHECK(cli.run({"edit", "A4K7QZ2M", "--file", "docs/"}).exit_code ==
        ExitCode::success);
  CHECK(cli.run({"check"}).out == "no problems in 1 item\n");
}

TEST_CASE("check looks for attached paths in the project they name") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"a.cpp"});
  const std::filesystem::path infra = put_repo(cli, "infra", 'b', {"b.cpp"});
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    a.cpp infra:b.cpp infra:a.cpp\n");
  const Output output = cli.run({"check"});
  CHECK(output.out.starts_with("warning: A4K7QZ2M: attached path infra:a.cpp "
                               "isn't in " +
                               infra.generic_string() + "\n"));
  CHECK(output.out.ends_with("\n" + totals(cli, "1 warning")));
}

TEST_CASE("check is fine with a path that's in any copy of the repo") {
  TestCli cli;
  const std::filesystem::path repo = put_repo(cli, "webapp", 'a', {"a.cpp"});
  const std::filesystem::path copy = repo.parent_path() / "copy";
  put_files(copy, {".git/", "b.cpp"});
  jumpring::remember_repo(StoreLayout(cli.store()),
                          {.path = copy, .roots = {hash('a')}});
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    a.cpp b.cpp\n");
  CHECK(cli.run({"check"}).out == "no problems in 1 item\n");
}

TEST_CASE("check can't tell if a path exists without a copy of the repo") {
  TestCli cli;
  put_projects(cli, "- webapp :: " + hash('a') + "\n");
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  webapp\n:FILES:    a.cpp\n");
  const Output output = cli.run({"check"});
  CHECK(output.out == "no problems in 1 item\n");
  CHECK(output.err.empty()); // it would say so on every other computer
}

TEST_CASE("check looks for attached paths in the home directory") {
  TestCli cli;
  put_files(cli.invocation.home, {".gitconfig"});
  put(cli, "A4K7QZ2M", "TODO Ship it", ":FILES:    ~/ ~/.gitconfig ~/.vimrc\n");
  SUBCASE("known") {
    const Output output = cli.run({"check"});
    CHECK(output.out.starts_with("warning: A4K7QZ2M: attached path ~/.vimrc "
                                 "isn't in your home directory\n"));
    CHECK(output.out.ends_with("\n" + totals(cli, "1 warning")));
  }
  SUBCASE("unknown") {
    cli.invocation.home.clear();
    CHECK(cli.run({"check"}).out == "no problems in 1 item\n");
  }
}

TEST_CASE("check ignores missing paths of items that are done or dropped") {
  // Files come and go. That's no reason to change a finished item.
  TestCli cli;
  put_repo(cli, "webapp", 'a', {});
  const std::string properties = ":PROJECT:  webapp\n:FILES:    gone.cpp\n";
  put(cli, "A4K7QZ2M", "DONE Ship it", properties);
  put(cli, "B7QM2D9X", "DROPPED Set up mail", properties);
  CHECK(cli.run({"check"}).out == "no problems in 2 items\n");

  put(cli, "C2MZZZZZ", "A note", ":KIND:     note\n" + properties);
  CHECK(cli.run({"check"}).out.starts_with("warning: C2MZZZZZ: attached path"));
}

TEST_CASE("check reports a path in a project that projects.org doesn't have") {
  TestCli cli;
  put_projects(cli, "- webapp ::\n");
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    infra:auth/ infra:b.cpp\n");
  const Output output = cli.run({"check"});
  CHECK(
      output.out ==
      "error: A4K7QZ2M: has paths in project infra, which isn't in "
      "projects.org: infra:auth/, infra:b.cpp\n"
      "    if it was renamed in projects.org, change the name back; else run: "
      "jr edit A4K7QZ2M --file PATH, with a --file for each path to keep, "
      "or: jr edit A4K7QZ2M --file none\n" +
          totals(cli, "1 error"));
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("check still checks the items if it can't read projects.org") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO [#Z] Ship it", ":PROJECT:  webapp\n");
  // There, but not a file that can be read.
  std::filesystem::create_directory(StoreLayout(cli.store()).projects);
  const Output output = cli.run({"check"});
  CHECK(output.out.find("A4K7QZ2M: line 2: can't read priority") !=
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
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  infra\n");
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
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  infra\n:PROJECT:  webapp\n");
  CHECK(cli.run({"check"}).out.find("has no items") == std::string::npos);

  jumpring::write_file(StoreLayout(cli.store()).items / "A4K7QZ2M.org",
                       "no heading here\n");
  CHECK(cli.run({"check"}).out.find("has no items") == std::string::npos);
}

TEST_CASE("check has nothing to say about a repo that has a project") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  webapp fork\n");
  // Forks may share a root.
  put_projects(cli,
               "- webapp :: " + hash('a') + "\n- fork :: " + hash('a') + "\n");
  SUBCASE("never seen before") { enter_repo(cli, {{hash('a')}}); }
  SUBCASE("with a second root") {
    enter_repo(cli, {{hash('a'), hash('b')}}, {hash('a')});
  }
  const Output output = cli.run({"check"});
  CHECK(output.out == "no problems in 1 item\n");
  CHECK(output.err.empty());
}

TEST_CASE("check warns that the current repo's root changed") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  webapp\n");
  const std::string projects = "- webapp :: " + hash('a') + "\n";
  put_projects(cli, projects);
  enter_repo(cli, {{hash('b'), hash('c')}}, {hash('a')});
  const std::string expected =
      "warning: root changed at ~/repo, which was in project webapp\n"
      "    add this to webapp's line in projects.org: " +
      hash('b') + " " + hash('c') +
      " (jr add does that here, without --proj or --global); or if it's "
      "another repo now, add its first item with: jr add TITLE --proj "
      "NEWNAME\n" +
      totals(cli, "1 warning");
  const Output output = cli.run({"check"});
  CHECK(output.out == expected);
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);

  // It changed nothing, not even what jr remembers: only that shows that the
  // root changed.
  CHECK(jumpring::read_file(StoreLayout(cli.store()).projects) == projects);
  CHECK(cli.run({"check"}).out == expected);

  // The fix works.
  CHECK(cli.run({"add", "Title"}).exit_code == ExitCode::success);
  CHECK(cli.run({"check"}).out == "no problems in 2 items\n");
}

TEST_CASE("check names every project that a repo with a new root was in") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  webapp fork\n");
  put_projects(cli,
               "- webapp :: " + hash('a') + "\n- fork :: " + hash('a') + "\n");
  enter_repo(cli, {{hash('b')}}, {hash('a')});
  // jr add would ask which one, so it's no fix.
  CHECK(cli.run({"check"}).out ==
        "warning: root changed at ~/repo, which was in projects webapp, fork\n"
        "    add this to the line of the one it belongs to in projects.org: " +
            hash('b') +
            "; or if it's another repo now, add its first item with: jr add "
            "TITLE --proj NEWNAME\n" +
            totals(cli, "1 warning"));
}

TEST_CASE("check says on stderr that the current repo has no project") {
  TestCli cli;
  enter_repo(cli, {{hash('b')}});
  const Output output = cli.run({"check"});
  CHECK(output.out == "no problems in 0 items\n");
  CHECK(output.err == "this repo has no project yet; jr add registers it\n");
  CHECK(output.exit_code == ExitCode::success);
  CHECK(jumpring::load_path_cache(StoreLayout(cli.store())).empty());
}

TEST_CASE("check suggests no project if projects.org has unreadable lines") {
  // The repo may be on one of them, with its new root too.
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  webapp\n");
  put_projects(cli, "- webapp :: " + hash('a') + "\n- shop : abc\n");
  SUBCASE("no project") { enter_repo(cli, {{hash('b')}}); }
  SUBCASE("a new root") { enter_repo(cli, {{hash('b')}}, {hash('a')}); }
  const Output output = cli.run({"check"});
  CHECK(output.out.starts_with("warning: projects.org, line 2: can't read"));
  CHECK(output.out.ends_with("\n" + totals(cli, "1 warning")));
  CHECK(output.err == "found no project for this repo, but projects.org has "
                      "lines that can't be read\n");
}

TEST_CASE("check still checks the rest if it can't recognize the repo") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO [#Z] Ship it");
  std::string expected;
  SUBCASE("no commits") {
    enter_repo(cli, std::vector<std::string>());
    expected = "jr can't recognize this repo yet: it has no commits\n";
  }
  SUBCASE("a shallow clone") {
    enter_repo(cli, std::nullopt, {hash('a')});
    expected = "jr can't recognize this repo yet: it's a shallow clone, "
               "without its first commits\n";
  }
  SUBCASE("git can't read it") {
    enter_repo(cli, std::vector<std::string>());
    cli.invocation.root_commits = [](const std::filesystem::path&)
        -> std::optional<std::vector<std::string>> {
      throw jumpring::JrError("git can't read it", ExitCode::failed);
    };
    expected = "warning: can't check the current repo: git can't read it\n";
  }
  SUBCASE("git can't be started") {
    enter_repo(cli, std::vector<std::string>());
    const std::system_error error(
        std::make_error_code(std::errc::permission_denied), "git");
    cli.invocation.root_commits = [error](const std::filesystem::path&)
        -> std::optional<std::vector<std::string>> { throw error; };
    expected = std::string("warning: can't check the current repo: ") +
               error.what() + "\n";
  }
  const Output output = cli.run({"check"});
  CHECK(output.out == "error: A4K7QZ2M: line 2: can't read priority [#Z]\n"
                      "    use [#A], [#B] or [#C]\n" +
                          totals(cli, "1 error"));
  CHECK(output.err == expected);
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("check doesn't run git if it can't read projects.org") {
  TestCli cli;
  std::filesystem::create_directories(StoreLayout(cli.store()).projects);
  enter_repo(cli, {{hash('b')}});
  int git_runs = 0;
  cli.invocation.root_commits = [&git_runs](const std::filesystem::path&) {
    ++git_runs;
    return std::vector{hash('b')};
  };
  const Output output = cli.run({"check"});
  CHECK(output.exit_code == ExitCode::invalid);
  CHECK(output.err.empty());
  CHECK(git_runs == 0);
}

TEST_CASE("check takes no arguments") {
  TestCli cli;
  const Output output = cli.run({"check", "A4K"});
  CHECK(output.exit_code == ExitCode::invalid);
  CHECK(output.err == "error: check takes no arguments: it always looks at "
                      "the whole store; for one item, use jr show\n");
}

TEST_CASE("check --leaks names each item that a file gives away") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "Mail notes");
  jumpring::write_file(cli.invocation.cwd / "a.cpp",
                       "int a;\r\n// fix#A4K, B7QM2D9X\r\n\r\n// #a4k7\r\n");
  const Output output = cli.run({"check", "--leaks", "a.cpp"});
  CHECK(output.out == "a.cpp:2: #A4K -> A4K TODO Ship it\n"
                      "a.cpp:2: B7QM2D9X -> B7Q note Mail notes\n"
                      "a.cpp:4: #a4k7 -> A4K TODO Ship it\n"
                      "3 leaks: only you can look up these items, so write "
                      "what they say instead\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("check --leaks reads stdin without a file, or with -") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  cli.invocation.read_stdin = [] { return std::string("fix: mail\n\n#A4K"); };
  std::vector<std::string> args = {"check", "--leaks"};
  SUBCASE("no file") {}
  SUBCASE("-") { args.emplace_back("-"); }
  const Output output = cli.run(args);
  CHECK(output.out == "line 3: #A4K -> A4K TODO Ship it\n"
                      "1 leak: only you can look up these items, so write "
                      "what they say instead\n");
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("check --leaks shows every item that a handle can stand for") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "A4KZZZZZ", "TODO Set up mail");
  cli.invocation.read_stdin = [] { return std::string("#A4K"); };
  CHECK(cli.run({"check", "--leaks"}).out ==
        "line 1: #A4K -> A4K7 TODO Ship it\n"
        "line 1: #A4K -> A4KZ TODO Set up mail\n"
        "1 leak: only you can look up these items, so write what they say "
        "instead\n");
}

TEST_CASE("check --leaks finds the ID of a file it can't read as an item") {
  TestCli cli;
  std::filesystem::create_directories(StoreLayout(cli.store()).items);
  jumpring::write_file(StoreLayout(cli.store()).items / "A4K7QZ2M.org", "?");
  cli.invocation.read_stdin = [] { return std::string("#A4K"); };
  const Output output = cli.run({"check", "--leaks"});
  CHECK(output.out.starts_with("line 1: #A4K -> A4K unreadable\n"));
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("check --leaks succeeds if there are none") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO [#Z] Ship it"); // only plain check reports this
  cli.invocation.read_stdin = [] { return std::string("#FFF #B7Q\n"); };
  const Output output = cli.run({"check", "--leaks"});
  CHECK(output.out == "no leaks\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("check --leaks refuses what it can't scan") {
  TestCli cli;
  SUBCASE("two files") {
    const Output output = cli.run({"check", "--leaks", "a.cpp", "b.cpp"});
    CHECK(output.err == "error: check --leaks takes one file\n");
    CHECK(output.exit_code == ExitCode::invalid);
  }
  SUBCASE("a missing file") {
    const Output output = cli.run({"check", "--leaks", "a.cpp"});
    CHECK(output.err.starts_with("error: can't read a.cpp: "));
    CHECK(output.out.empty());
    CHECK(output.exit_code == ExitCode::failed);
  }
  SUBCASE("a terminal") {
    cli.invocation.stdin_is_terminal = true;
    const Output output = cli.run({"check", "--leaks"});
    CHECK(output.err == "error: check --leaks needs a file, or text piped "
                        "into it\n");
    CHECK(output.exit_code == ExitCode::invalid);
  }
}
