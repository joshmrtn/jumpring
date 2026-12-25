#include "platform/platform.hpp"

#include "../child.hpp"
#include "../scoped_env.hpp"
#include "../temp_dir.hpp"
#include "doctest/doctest.h"

#include <array>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

using jumpring::is_terminal;
using jumpring::ProcessResult;
using jumpring::run_process;
using jumpring::utf8_env;

namespace {

// "é🐸", in UTF-8 and as Windows stores it.
constexpr const char* odd_text = "\xC3\xA9\xF0\x9F\x90\xB8";
#ifdef _WIN32
void set_odd_variable() {
  SetEnvironmentVariableW(L"JR_TEST_ODD", L"\u00E9\U0001F438");
}
#else
void set_odd_variable() { setenv("JR_TEST_ODD", odd_text, 1); }
#endif

// Runs this test program as a child: see child_main().
ProcessResult run_child(std::vector<std::string> args,
                        const jumpring::Environment& env = utf8_env()) {
  args.insert(args.begin(), std::string(child_flag));
  const std::u8string program = test_program().u8string();
  return run_process(std::string(program.begin(), program.end()), args, env);
}

} // namespace

int child_main(int argc, const char* const* argv) {
  jumpring::init_console();
  // The first one is child_flag.
  const std::vector<std::string> args = jumpring::utf8_args(argc, argv);
  const std::string& what = args.at(1);
  if (what == "args") {
    for (std::size_t i = 2; i < args.size(); ++i) {
      std::printf("[%s]\n", args[i].c_str());
    }
  } else if (what == "exit") {
    return std::stoi(args.at(2));
  } else if (what == "both") {
    std::fputs("to stdout\n", stdout);
    std::fflush(stdout);
    std::fputs("to stderr\n", stderr);
  } else if (what == "much") {
    std::fputs(std::string(1'000'000, 'x').c_str(), stdout);
  } else if (what == "env") {
    const auto env = utf8_env();
    const auto found = env.find(args.at(2));
    std::puts(found == env.end() ? "none" : found->second.c_str());
  } else if (what == "stdin") {
    std::puts(std::getchar() == EOF ? "empty" : "not empty");
  }
  return 0;
}

TEST_CASE("run_process passes every argument on unchanged") {
  const std::vector<std::string> args = {
      "plain",
      "",
      "two words",
      "tab\there",
      "\"quoted\"",
      "a \"b c\" d",
      R"(C:\My Docs\)",
      R"(back\slash)",
      R"(\\server\x y\\)",
      R"(slash quote \" and \\")",
      "%PATH% $HOME * & | > ^ '",
      odd_text,
  };
  std::vector<std::string> child_args = {"args"};
  child_args.insert(child_args.end(), args.begin(), args.end());
  std::string expected;
  for (const std::string& arg : args) {
    expected += "[" + arg + "]\n";
  }
  const ProcessResult result = run_child(child_args);
  CHECK(result.output == expected);
  CHECK(result.exit_code == 0);
}

TEST_CASE("run_process returns the exit code") {
  CHECK(run_child({"exit", "0"}).exit_code == 0);
  CHECK(run_child({"exit", "3"}).exit_code == 3);
  CHECK(run_child({"exit", "128"}).exit_code == 128);
}

TEST_CASE("run_process returns stdout and stderr together") {
  CHECK(run_child({"both"}).output == "to stdout\nto stderr\n");
}

TEST_CASE("run_process reads more output than fits in a pipe") {
  CHECK(run_child({"much"}).output == std::string(1'000'000, 'x'));
}

TEST_CASE("run_process gives the program an empty stdin") {
  CHECK(run_child({"stdin"}).output == "empty\n");
}

TEST_CASE("run_process says when the program doesn't exist") {
  try {
    run_process("jumpring-no-such-program", {});
    FAIL("no exception");
  } catch (const std::system_error& error) {
    CHECK(error.code() == std::errc::no_such_file_or_directory);
  }
}

#ifdef _WIN32
TEST_CASE("run_process doesn't look in the current directory") {
  const TempDir dir;
  const std::string name = "jumpring-planted.exe";
  std::filesystem::copy_file(test_program(), dir.path() / name);
  // Some shells set this, and then Windows itself skips the current directory.
  const ScopedEnv no_help("NoDefaultCurrentDirectoryInExePath");
  const std::filesystem::path before = std::filesystem::current_path();
  std::filesystem::current_path(dir.path());
  // Windows takes an empty entry for the current directory.
  for (const char* const path :
       {R"(C:\Windows)", R"(C:\Windows;;C:\Windows\System32)", R"(;C:\Windows)",
        R"(C:\Windows;)", ";"}) {
    CAPTURE(std::string(path));
    const ScopedEnv scoped_path("PATH", path);
    CHECK_THROWS_AS(run_process(name, {std::string(child_flag), "exit", "0"}),
                    std::system_error);
  }
  std::filesystem::current_path(before);
}
#else
TEST_CASE("run_process works if jr's parent ignores the end of processes") {
  // Programs inherit this, and then the system throws away exit codes.
  const auto before = std::signal(SIGCHLD, SIG_IGN);
  CHECK(run_child({"exit", "3"}).exit_code == 3);
  std::signal(SIGCHLD, before);
}
#endif

TEST_CASE("run_process gives the program the environment it's told to") {
  auto env = utf8_env();
  env["JR_TEST_CHILD"] = odd_text;
  const std::string expected = std::string(odd_text) + "\n";
  CHECK(run_child({"env", "JR_TEST_CHILD"}, env).output == expected);

  const ScopedEnv variable("JR_TEST_CHILD", "mine");
  CHECK(run_child({"env", "JR_TEST_CHILD"}).output == "mine\n");
  env.erase("JR_TEST_CHILD");
  CHECK(run_child({"env", "JR_TEST_CHILD"}, env).output == "none\n");
}

TEST_CASE("utf8_env has the variables in UTF-8") {
  set_odd_variable();
  const auto env = utf8_env();
  REQUIRE(env.contains("JR_TEST_ODD"));
  CHECK(env.at("JR_TEST_ODD") == odd_text);
  CHECK_FALSE(env.contains("JR_TEST_MISSING"));
  CHECK_FALSE(env.contains(""));
}

TEST_CASE("home_dir is an existing directory") {
  CHECK(std::filesystem::is_directory(jumpring::home_dir()));
}

TEST_CASE("is_terminal says no to a file and the null device") {
  const TempDir dir;
#ifdef _WIN32
  const char* null_device = "NUL";
#else
  const char* null_device = "/dev/null";
#endif
  for (const std::string& name :
       {(dir.path() / "file").string(), std::string(null_device)}) {
    CAPTURE(name);
    std::FILE* file = std::fopen(name.c_str(), "wb");
    REQUIRE(file != nullptr);
    CHECK_FALSE(is_terminal(file));
    std::fclose(file);
  }
}

#ifndef _WIN32
TEST_CASE("utf8_args leaves out the program's name") {
  const std::array argv = {"jr", "add", "", odd_text};
  CHECK(jumpring::utf8_args(4, argv.data()) ==
        std::vector<std::string>{"add", "", odd_text});
  CHECK(jumpring::utf8_args(1, argv.data()).empty());
  CHECK(jumpring::utf8_args(0, argv.data()).empty());
}
#endif
