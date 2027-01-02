#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"
#include "test_cli.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using jumpring::ExitCode;
using jumpring::Output;
using jumpring::StoreLayout;

namespace {

// The IDs that `about` lists, in order. It must work, with this on stderr.
std::string ids(TestCli& cli, const std::string& path,
                const std::string& err = "",
                const std::vector<std::string>& flags = {}) {
  std::vector<std::string> args = {"about", path};
  args.insert(args.end(), flags.begin(), flags.end());
  const Output output = cli.run(args);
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

// An open TODO with these lines for :PROJECT: and :FILES:.
void put_attached(const TestCli& cli, const std::string& id,
                  const std::string& project, const std::string& files) {
  put(cli, id, "TODO Title",
      (project.empty() ? "" : ":PROJECT:  " + project + "\n") +
          ":FILES:    " + files + "\n");
}

} // namespace

TEST_CASE("about prints the same table as ls, and nothing without a match") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"src/a.cpp", "b.cpp"});
  put(cli, "A4K00000", "TODO [#A] Fix the login page",
      ":PROJECT:  webapp\n:FILES:    src/\n:SUMMARY:  Session expires\n");
  const Output output = cli.run({"about", "src/a.cpp"});
  CHECK(output.err.empty());
  CHECK(output.out == "items[1]{id\tkind\tstatus\tpriority\tdue\tproject\ttitle"
                      "\tsummary}:\n"
                      "  A4K\ttodo\tTODO\t1\t-\twebapp\tFix the login page\t"
                      "Session expires\n");
  const Output none = cli.run({"about", "b.cpp"});
  CHECK(none.out.empty());
  CHECK(none.err.empty());
  CHECK(none.exit_code == ExitCode::success);
}

TEST_CASE("about finds what's attached to the path or a directory above it") {
  TestCli cli;
  cli.invocation.cwd =
      put_repo(cli, "webapp", 'a', {"src/auth/a.cpp", "src/authors.cpp"});
  put_attached(cli, "A1000000", "webapp", "src/auth/a.cpp");
  put_attached(cli, "B1000000", "webapp", "src/auth/");
  put_attached(cli, "C1000000", "webapp", "docs/ src");
  put_attached(cli, "D1000000", "webapp", "src/authors.cpp");
  CHECK(ids(cli, "src/auth/a.cpp") == "A10 B10 C10");
  CHECK(ids(cli, "src/auth") == "B10 C10");
  CHECK(ids(cli, "src/auth/") == "B10 C10");
  CHECK(ids(cli, "src/authors.cpp") == "C10 D10");
  CHECK(ids(cli, ".") == "");
}

TEST_CASE("about shows open TODOs and notes, not finished items") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
  const std::string attached = ":PROJECT:  webapp\n:FILES:    a\n";
  put(cli, "A1000000", "Note", ":KIND:     note\n" + attached);
  put(cli, "B1000000", "TODO Open", attached);
  put(cli, "C1000000", "DONE Done", attached);
  put(cli, "D1000000", "DROPPED Dropped", attached);
  put(cli, "E1000000", "DROPPED Note", ":KIND:     note\n" + attached);
  CHECK(ids(cli, "a") == "B10 A10");
}

TEST_CASE("about goes by the repo that the path is in, not the current one") {
  TestCli cli;
  const std::filesystem::path webapp = put_repo(cli, "webapp", 'a', {"a"});
  const std::filesystem::path infra = put_repo(cli, "infra", 'b', {"a"});
  put_attached(cli, "A1000000", "webapp", "a");
  put_attached(cli, "B1000000", "infra", "a");
  put_attached(cli, "C1000000", "", "infra:a");
  put_attached(cli, "D1000000", "webapp", "infra:a");
  // No way to tell which repo this is in.
  put_attached(cli, "E1000000", "webapp infra", "a");
  cli.invocation.cwd = webapp;
  CHECK(ids(cli, "a") == "A10");
  CHECK(ids(cli, (infra / "a").string()) == "B10 C10 D10");
  CHECK(ids(cli, "../infra/./a") == "B10 C10 D10");
  cli.invocation.cwd = webapp.parent_path();
  CHECK(ids(cli, "infra/a") == "B10 C10 D10");
}

TEST_CASE("about finds paths in the home directory, inside a repo or not") {
  TestCli cli;
  const std::filesystem::path repo = put_repo(cli, "webapp", 'a', {"src/a"});
  cli.invocation.home = repo.parent_path();
  put_files(cli.invocation.home, {".config/git/ignore"});
  put_attached(cli, "A1000000", "", "~/.config/git/");
  put_attached(cli, "B1000000", "", "~/webapp/src/");
  put_attached(cli, "C1000000", "webapp", "src/");
  put_attached(cli, "D1000000", "", "~/");
  CHECK(ids(cli, "~/.config/git/ignore") == "A10 D10");
  CHECK(ids(cli, (cli.invocation.home / ".config/git").string()) == "A10 D10");
  CHECK(ids(cli, "webapp/src/a") == "B10 C10 D10");
  CHECK(ids(cli, "~") == "D10");
}

TEST_CASE("about without a home directory only finds paths in repos") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
  cli.invocation.home.clear();
  put_attached(cli, "A1000000", "webapp", "a");
  put_attached(cli, "B1000000", "", "~/");
  CHECK(ids(cli, "a") == "A10");
  const Output output = cli.run({"about", "~/a"});
  CHECK(output.err ==
        "error: can't find ~/a: jr doesn't know where your home directory "
        "is\n");
  CHECK(output.exit_code == ExitCode::failed);
}

TEST_CASE("about finds paths that were written by hand in a longer form") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"src/a b"});
  put_attached(cli, "A1000000", "webapp", "\"./src//x/../a b\"");
  CHECK(ids(cli, "src/a b") == "A10");
}

TEST_CASE("about says so if nothing matches a path that doesn't exist") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"src/"});
  put_attached(cli, "A1000000", "webapp", "src/");
  CHECK(ids(cli, "scr/new.cpp", "scr/new.cpp doesn't exist\n") == "");
  CHECK(ids(cli, "src/new.cpp") == "A10"); // it may be about to be written
}

TEST_CASE("about runs git once for a repo it doesn't know") {
  TestCli cli;
  const std::filesystem::path repo = put_repo(cli, "webapp", 'a', {});
  const std::filesystem::path copy = repo.parent_path() / "copy";
  put_files(copy, {".git/", "a"});
  put_attached(cli, "A1000000", "webapp", "a");
  int git_runs = 0;
  cli.invocation.root_commits = [&](const std::filesystem::path& path) {
    CHECK(path == copy);
    ++git_runs;
    return std::vector{std::string(40, 'a')};
  };
  CHECK(ids(cli, "copy/a") == "A10");
  CHECK(ids(cli, "copy/a") == "A10");
  CHECK(git_runs == 1);
}

TEST_CASE("about knows the repo's top directory with a slash at the end") {
  TestCli cli;
  const std::filesystem::path repo = put_repo(cli, "webapp", 'a', {});
  cli.invocation.cwd = repo;
  cli.invocation.root_commits = [](const std::filesystem::path&)
      -> std::optional<std::vector<std::string>> {
    throw std::runtime_error("git ran");
  };
  // By hand, since --file refuses it: everything in the repo.
  put_attached(cli, "A1000000", "", "webapp:./");
  CHECK(ids(cli, ".") == "A10");
  CHECK(ids(cli, repo.string()) == "A10");
  CHECK(ids(cli, repo.string() + "/") == "A10");
}

TEST_CASE("about finds what an outer repo attaches to a repo inside it") {
  TestCli cli;
  const std::filesystem::path outer = put_repo(cli, "webapp", 'a', {});
  const std::filesystem::path inner = outer / "vendor" / "lib";
  put_files(inner, {".git/", "a"});
  cli.invocation.cwd = outer;
  cli.invocation.root_commits = [&](const std::filesystem::path& path) {
    CHECK(path == inner);
    return std::vector{std::string(40, 'b')};
  };
  const StoreLayout store(cli.store());
  jumpring::write_file(store.projects, jumpring::read_file(store.projects) +
                                           "- lib :: " + std::string(40, 'b') +
                                           "\n");
  put_attached(cli, "A1000000", "webapp", "vendor/lib/");
  put_attached(cli, "B1000000", "webapp", "vendor/");
  put_attached(cli, "C1000000", "lib", "a");
  put_attached(cli, "D1000000", "webapp", "a"); // not the one in lib
  CHECK(ids(cli, "vendor/lib/a") == "A10 B10 C10");
  CHECK(ids(cli, "vendor/lib") == "A10 B10");
}

TEST_CASE("about goes on if the system can't look a path up") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"src/"});
  put_attached(cli, "A1000000", "webapp", "src/");
  // Too long for a name, which is an error on Linux, not just a missing file.
  CHECK(ids(cli, "src/" + std::string(300, 'x')) == "A10");
}

TEST_CASE("about still finds paths at home if it can't recognize the repo") {
  TestCli cli;
  const std::filesystem::path repo = cli.invocation.cwd / "webapp";
  put_files(repo, {".git/", "a"});
  cli.invocation.home = cli.invocation.cwd;
  put_attached(cli, "A1000000", "", "~/webapp/");
  const std::string start =
      "warning: can't tell which project ~/webapp is in: ";

  cli.invocation.root_commits = [](const std::filesystem::path&)
      -> std::optional<std::vector<std::string>> {
    throw std::runtime_error("git isn't installed");
  };
  CHECK(ids(cli, "webapp/a", start + "git isn't installed\n") == "A10");

  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::optional<std::vector<std::string>>();
  };
  CHECK(ids(cli, "webapp/a",
            start + "it's a shallow clone, without its first commits\n") ==
        "A10");

  // Nothing can be attached to these, so there's nothing to say.
  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector<std::string>();
  };
  CHECK(ids(cli, "webapp/a") == "A10");
  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector{std::string(40, 'f')};
  };
  CHECK(ids(cli, "webapp/a") == "A10");
}

TEST_CASE("about says which files it can't read") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
  put(cli, "B1000000", "TODO Title");
  jumpring::write_file(StoreLayout(cli.store()).items / "B1000000.org", "x\n");
  CHECK(ids(cli, "a", "warning: can't read B10; jr show says what's wrong\n") ==
        "");
}

TEST_CASE("about takes -n") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
  put_attached(cli, "A1000000", "webapp", "a");
  put_attached(cli, "B1000000", "webapp", "a");
  const Output output = cli.run({"about", "a", "-n", "1"});
  CHECK(output.err == "1 of 2 shown; use -n for more\n");
  CHECK(std::ranges::count(output.out, '\n') == 2);
}

TEST_CASE("about --once shows an item once per key") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"src/a", "src/b"});
  put_attached(cli, "A1000000", "webapp", "src/");
  put_attached(cli, "B1000000", "webapp", "src/b");
  CHECK(ids(cli, "src/a", "", {"--once", "one"}) == "A10");
  CHECK(ids(cli, "src/a", "", {"--once", "one"}) == "");
  CHECK(ids(cli, "src/b", "", {"--once", "one"}) == "B10");
  CHECK(ids(cli, "src/b", "", {"--once", "two"}) == "A10 B10");
  // Without the flag, it shows all of them, and they don't count as seen.
  CHECK(ids(cli, "src/b") == "A10 B10");
  CHECK(ids(cli, "src/b", "", {"--once", "three"}) == "A10 B10");
}

TEST_CASE("about --once shows an item again after any change to its file") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
  put_attached(cli, "A1000000", "webapp", "a");
  put_attached(cli, "B1000000", "webapp", "a");
  const std::vector<std::string> once = {"--once", "key"};
  CHECK(ids(cli, "a", "", once) == "A10 B10");
  // Not in the table, but still a change.
  CHECK(cli.run({"comment", "B10", "Hello"}).exit_code == ExitCode::success);
  CHECK(ids(cli, "a", "", once) == "B10");
  CHECK(ids(cli, "a", "", once) == "");

  // Another time, but the same text.
  const std::filesystem::path file =
      StoreLayout(cli.store()).items / "A1000000.org";
  std::filesystem::last_write_time(
      file, std::filesystem::last_write_time(file) - std::chrono::hours(1));
  CHECK(ids(cli, "a", "", once) == "");
}

TEST_CASE("about --once only counts the items it printed as seen") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
  put_attached(cli, "A1000000", "webapp", "a");
  put(cli, "B1000000", "TODO [#A] Title", ":PROJECT:  webapp\n:FILES:    a\n");
  put_attached(cli, "C1000000", "webapp", "a");
  const std::vector<std::string> once = {"--once", "key", "-n", "1"};
  CHECK(ids(cli, "a", "1 of 3 shown; use -n for more\n", once) == "B10");
  CHECK(ids(cli, "a", "1 of 2 shown; use -n for more\n", once) == "A10");
  CHECK(ids(cli, "a", "", once) == "C10");
  CHECK(ids(cli, "a", "", once) == "");
}

TEST_CASE("about --once doesn't count items as seen if printing failed") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
  put_attached(cli, "A1000000", "webapp", "a");
  CHECK_FALSE(cli.run_unprinted({"about", "a", "--once", "key"}).out.empty());
  CHECK(ids(cli, "a", "", {"--once", "key"}) == "A10");
  CHECK(ids(cli, "a", "", {"--once", "key"}) == "");
}

TEST_CASE("about --once keeps what another process saved meanwhile") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a", "b"});
  put_attached(cli, "A1000000", "webapp", "a");
  put_attached(cli, "B1000000", "webapp", "b");
  const Output output = cli.run_unprinted({"about", "a", "--once", "key"});
  CHECK(ids(cli, "b", "", {"--once", "key"}) == "B10");
  REQUIRE(output.after_print);
  output.after_print();
  CHECK(ids(cli, "a", "", {"--once", "key"}) == "");
  CHECK(ids(cli, "b", "", {"--once", "key"}) == "");
}

TEST_CASE("about --once still shows items if it can't remember them") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
  put_attached(cli, "A1000000", "webapp", "a");
  // A file where the directory should be.
  jumpring::write_file(StoreLayout(cli.store()).seen, "");
  CHECK(ids(cli, "a", "", {"--once", "key"}) == "A10");
  CHECK(ids(cli, "a", "", {"--once", "key"}) == "A10");
}

TEST_CASE("about --once only mentions a missing path if nothing is attached") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
  put_attached(cli, "A1000000", "webapp", "gone");
  CHECK(ids(cli, "gone", "", {"--once", "key"}) == "A10");
  CHECK(ids(cli, "gone", "", {"--once", "key"}) == "");
  CHECK(ids(cli, "typo", "typo doesn't exist\n", {"--once", "key"}) == "");
}

TEST_CASE("about refuses an empty key") {
  TestCli cli;
  const Output output = cli.run({"about", "a", "--once", ""});
  CHECK(output.out.empty());
  CHECK(output.err == "error: --once needs a key, such as a session's ID\n");
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("about needs one path") {
  TestCli cli;
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{
           {"about"}, {"about", ""}, {"about", "a", "b"}}) {
    const Output output = cli.run(args);
    CHECK(output.out.empty());
    CHECK(output.err == "error: about needs one path, such as jr about "
                        "src/main.cpp\n");
    CHECK(output.exit_code == ExitCode::invalid);
  }
}

#ifdef _WIN32
TEST_CASE("about works on network paths") {
  TestCli cli;
  const std::filesystem::path repo = put_repo(cli, "webapp", 'a', {"src/a"});
  // Starts like \\\\server\\share, but leads to this computer.
  const std::filesystem::path network = R"(\\.\)" + repo.string();
  jumpring::remember_repo(StoreLayout(cli.store()),
                          {.path = network, .roots = {std::string(40, 'a')}});
  cli.invocation.cwd = network;
  put_attached(cli, "A1000000", "webapp", "src/");
  CHECK(ids(cli, "src/a") == "A10");
  CHECK(ids(cli, "docs/../src/a") == "A10");
  CHECK(ids(cli, network.string() + R"(\src\a)") == "A10");
}

TEST_CASE("about takes every spelling of a path on Windows") {
  TestCli cli;
  const std::filesystem::path repo =
      put_repo(cli, "webapp", 'a', {"src/auth/a.cpp"});
  cli.invocation.cwd = repo;
  cli.invocation.home = repo.parent_path();
  put_attached(cli, "A1000000", "webapp", "src\\auth\\");
  put_attached(cli, "B1000000", "", "~/webapp/src/");
  CHECK(ids(cli, "src\\auth\\a.cpp") == "A10 B10");
  CHECK(ids(cli, "SRC/Auth/A.cpp") == "A10 B10");
  CHECK(ids(cli, "~\\webapp\\src\\auth") == "A10 B10");

  const std::string full = repo.generic_string() + "/src/auth/a.cpp";
  REQUIRE(full[1] == ':');
  const char drive = full[0];
  const char lower = static_cast<char>(std::tolower(drive));
  CHECK(ids(cli, lower + full.substr(1)) == "A10 B10");
  // As Git Bash writes it.
  CHECK(ids(cli, std::string("/") + lower + full.substr(2)) == "A10 B10");
  CHECK(ids(cli, std::string("/") + drive + full.substr(2)) == "A10 B10");
}
#endif
