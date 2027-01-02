#pragma once

#include "cli/args.hpp"
#include "core/date.hpp"
#include "core/error.hpp"
#include "core/timestamp.hpp"
#include "platform/platform.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

// Everything a command gets from outside. main() fills it in from the real
// world and tests by hand, so a test never depends on the clock, chance or the
// user's own store.
struct Invocation {
  std::string version;           // which build this is, for jr --version
  std::vector<std::string> args; // without the program's name
  Environment env;
  std::filesystem::path cwd;
  std::filesystem::path home; // empty if the system doesn't say
  // Reads all of stdin. A function, since reading when nobody asked for it
  // would wait forever at a terminal.
  std::function<std::string()> read_stdin;
  // root_commits() from cli/git.hpp. Tests pass their own, so they don't need
  // git.
  std::function<std::optional<std::vector<std::string>>(
      const std::filesystem::path& repo)>
      root_commits;

  // The same moment twice: for comparing with file times, and as the user's
  // clock shows it.
  std::chrono::system_clock::time_point now;
  Date today;
  TimeOfDay time;

  std::uint64_t seed = 0; // for new IDs
  bool stdin_is_terminal = false;
  bool stdout_is_terminal = false;
};

// What the program prints and exits with.
struct Output {
  std::string out = {};
  std::string err = {};
  ExitCode exit_code = ExitCode::success;
  // What to do once `out` was written, if anything: for noting that the user
  // has seen it. Not called if writing it failed. Must not throw.
  std::function<void()> after_print = {};
};

struct Context;

struct Command {
  std::string_view name;
  std::span<const FlagSpec> flags;
  Output (*handler)(Context&, const Args&);
  // Its part of jr help: how to call it, then a line or two on what it does.
  // Both texts end in a newline.
  std::string_view usage = {};
  // What jr NAME --help prints below that: every flag, and what else there is
  // to know.
  std::string_view details = {};
  // Whether jr help shows it. Not if it's only for programs to call.
  bool listed = true;
};

// What a command works with.
struct Context {
  const Invocation& invocation;
  std::span<const Command> commands; // all there are, for the help
  // Lines for stderr about what has been changed already. Unlike Output::err,
  // they're also printed if the command fails after that.
  std::string notices = {};
};

// Runs the command that the first argument names, or prints the help or,
// without arguments, the overview. Never throws: a failure becomes a message in
// `err` and an exit code.
Output run(const Invocation& invocation);

// The same with other commands than jumpring's own, for tests.
Output run(const Invocation& invocation, std::span<const Command> commands);

} // namespace jumpring
