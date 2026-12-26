#include "cli/run.hpp"

#include "core/error.hpp"
#include "doctest/doctest.h"
#include "test_cli.hpp"

#include <array>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using jumpring::Args;
using jumpring::Command;
using jumpring::Context;
using jumpring::ExitCode;
using jumpring::FlagKind;
using jumpring::FlagSpec;
using jumpring::JrError;
using jumpring::Output;

namespace {

constexpr std::array echo_flags = {
    FlagSpec{.name = "--loud", .kind = FlagKind::toggle}};

// Prints its first argument and today's date.
Output echo(Context& context, const Args& args) {
  std::string out = args.positionals.at(0);
  out += args.has("--loud") ? "! " : " ";
  out += context.invocation.today.text();
  return {.out = out + "\n"};
}

Output fail_busy(Context&, const Args&) {
  throw JrError("the store is busy", ExitCode::busy);
}

Output notice(Context& context, const Args& args) {
  context.notices += "changed something\n";
  if (!args.positionals.empty()) {
    throw JrError("the disk is full", ExitCode::failed);
  }
  return {.out = "done\n", .err = "warning: careful\n"};
}

Output fail_otherwise(Context&, const Args&) {
  throw std::runtime_error("disk full");
}

constexpr std::array commands = {
    Command{.name = "echo", .flags = echo_flags, .handler = echo},
    Command{.name = "busy", .flags = {}, .handler = fail_busy},
    Command{.name = "notice", .flags = {}, .handler = notice},
    Command{.name = "broken", .flags = {}, .handler = fail_otherwise},
};

Output run(std::vector<std::string> args) {
  TestCli cli;
  cli.invocation.args = std::move(args);
  return jumpring::run(cli.invocation, commands);
}

} // namespace

TEST_CASE("run prints notices, also if the command fails after them") {
  const Output worked = run({"notice"});
  CHECK(worked.out == "done\n");
  CHECK(worked.err == "changed something\nwarning: careful\n");
  const Output failed = run({"notice", "fail"});
  CHECK(failed.err == "changed something\nerror: the disk is full\n");
  CHECK(failed.exit_code == ExitCode::failed);
}

TEST_CASE("run calls the command with its arguments") {
  const Output output = run({"echo", "hi", "--loud"});
  CHECK(output.out == "hi! 2026-12-20\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("run refuses a command it doesn't know") {
  const Output output = run({"ecko", "hi"});
  CHECK(output.out.empty());
  CHECK(output.err ==
        "error: unknown command ecko (known: echo, busy, notice, broken)\n");
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("run needs a command") {
  const Output output = run({});
  CHECK(output.err ==
        "error: no command given (known: echo, busy, notice, broken)\n");
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("run reports arguments that don't fit the command") {
  const Output output = run({"busy", "--loud"});
  CHECK(output.err.starts_with("error: unknown flag --loud"));
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("run turns a JrError into its message and exit code") {
  const Output output = run({"busy"});
  CHECK(output.out.empty());
  CHECK(output.err == "error: the store is busy\n");
  CHECK(output.exit_code == ExitCode::busy);
}

TEST_CASE("run gives any other failure its own exit code") {
  const Output output = run({"broken"});
  CHECK(output.out.empty());
  CHECK(output.err == "error: disk full\n");
  CHECK(output.exit_code == ExitCode::failed);
}

TEST_CASE("run knows jumpring's own commands") {
  TestCli cli;
  const Output output = cli.run({"ad", "Title"});
  CHECK(output.err ==
        "error: unknown command ad (known: add, ls, ready, show)\n");
  CHECK(output.exit_code == ExitCode::invalid);
}
