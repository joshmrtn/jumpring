#include "cli/commands.hpp"
#include "core/error.hpp"
#include "doctest/doctest.h"
#include "test_cli.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using jumpring::Command;
using jumpring::ExitCode;
using jumpring::FlagSpec;
using jumpring::Output;

namespace {

void check_width(const std::string& text) {
  std::size_t start = 0;
  while (start < text.size()) {
    const std::size_t end = text.find('\n', start);
    CHECK(end - start <= 80);
    start = end + 1;
  }
}

} // namespace

TEST_CASE("jr help explains every command and fits on one screen") {
  TestCli cli;
  const Output output = cli.run({"help"});
  CHECK(output.exit_code == ExitCode::success);
  CHECK(output.err.empty());
  for (const std::string command :
       {"add", "ls", "ready", "find", "about", "show", "edit", "comment",
        "done", "drop", "reopen", "dep", "check", "help"}) {
    CAPTURE(command);
    CHECK(output.out.find("\njr " + command) != std::string::npos);
  }
  CHECK(std::ranges::count(output.out, '\n') <= 39);
  check_width(output.out);
}

TEST_CASE("jr --version prints which build it is") {
  TestCli cli;
  const Output output = cli.run({"--version"});
  CHECK(output.out == "jumpring abc1234\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK_FALSE(std::filesystem::exists(cli.store()));
  CHECK(cli.run({"help"}).out.find(", jr --version\n") != std::string::npos);
}

TEST_CASE("--version can be a title or the value of a flag") {
  TestCli cli;
  CHECK(cli.run({"add", "Title", "-s", "--version"}).err.empty());
  CHECK(cli.run({"ls"}).out.find("Title\t--version") != std::string::npos);
}

TEST_CASE("jr help doesn't create a store") {
  TestCli cli;
  cli.run({"help"});
  CHECK_FALSE(std::filesystem::exists(cli.store()));
}

TEST_CASE("each command's help names all its flags") {
  for (const Command& command :
       {jumpring::add_command(), jumpring::ls_command(),
        jumpring::ready_command(), jumpring::find_command(),
        jumpring::about_command(), jumpring::show_command(),
        jumpring::edit_command(), jumpring::comment_command(),
        jumpring::done_command(), jumpring::drop_command(),
        jumpring::reopen_command(), jumpring::dep_command(),
        jumpring::check_command()}) {
    CAPTURE(command.name);
    CHECK(command.usage.starts_with("jr " + std::string(command.name)));
    CHECK(command.usage.ends_with('\n'));
    CHECK(command.details.ends_with('\n'));
    for (const FlagSpec& flag : command.flags) {
      CAPTURE(flag.name);
      const std::string name(flag.name);
      // With what's before it: "-p" is also a part of "--proj".
      CHECK((command.usage.find("[" + name) != std::string_view::npos ||
             command.usage.find("|" + name) != std::string_view::npos));
      CHECK(command.details.find("\n    " + name + " ") !=
            std::string_view::npos);
    }
  }
}

TEST_CASE("--help and -h print the same as jr help") {
  TestCli cli;
  const std::string help = cli.run({"help"}).out;
  CHECK_FALSE(help.empty());
  CHECK(cli.run({"--help"}).out == help);
  CHECK(cli.run({"-h"}).out == help);
  CHECK(cli.run({"help", "help"}).out == help);
  CHECK(cli.run({"help", "--help"}).out == help);
}

TEST_CASE("jr COMMAND --help prints the usage and details of that command") {
  TestCli cli;
  for (const Command& command :
       {jumpring::add_command(), jumpring::ls_command(),
        jumpring::ready_command(), jumpring::find_command(),
        jumpring::about_command(), jumpring::show_command(),
        jumpring::edit_command(), jumpring::comment_command(),
        jumpring::done_command(), jumpring::drop_command(),
        jumpring::reopen_command(), jumpring::dep_command(),
        jumpring::check_command()}) {
    const std::string name(command.name);
    CAPTURE(name);
    const Output output = cli.run({name, "--help"});
    CHECK(output.out ==
          std::string(command.usage) + "\n" + std::string(command.details));
    CHECK(output.err.empty());
    CHECK(output.exit_code == ExitCode::success);
    check_width(output.out);
    CHECK(cli.run({name, "-h"}).out == output.out);
    CHECK(cli.run({"help", name}).out == output.out);
    CHECK(cli.run({"--help", name}).out == output.out);
  }
  CHECK_FALSE(std::filesystem::exists(cli.store()));
}

TEST_CASE("jr help refuses a command it doesn't know") {
  TestCli cli;
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{{"help", "ad"}, {"ad", "-h"}}) {
    const Output output = cli.run(args);
    CHECK(output.out.empty());
    CHECK(output.err == "error: unknown command ad (known: add, ls, ready, "
                        "find, about, show, edit, comment, done, drop, reopen, "
                        "dep, check, help)\n");
    CHECK(output.exit_code == ExitCode::invalid);
  }
}

TEST_CASE("--help can be the value of a flag") {
  TestCli cli;
  CHECK(cli.run({"add", "Title", "-s", "--help"}).err.empty());
  CHECK(cli.run({"ls"}).out.find("Title\t--help") != std::string::npos);
}

TEST_CASE("help can be a title") {
  TestCli cli;
  CHECK(cli.run({"add", "help"}).err.empty());
  CHECK(cli.run({"ls"}).out.find("\thelp\t") != std::string::npos);
}
