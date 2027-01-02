#include "cli/git.hpp"
#include "cli/run.hpp"
#include "core/date.hpp"
#include "core/error.hpp"
#include "platform/platform.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <exception>
#include <filesystem>
#include <random>
#include <stdexcept>
#include <string>

// The Makefile passes the real one. Tools that read compile_commands.json, such
// as clang-tidy, don't get it.
#ifndef JUMPRING_VERSION
#define JUMPRING_VERSION "unknown"
#endif

namespace {

std::string read_stdin() {
  std::string text;
  std::array<char, 16384> buffer;
  std::size_t size = 0;
  while ((size = std::fread(buffer.data(), 1, buffer.size(), stdin)) > 0) {
    text.append(buffer.data(), size);
  }
  if (std::ferror(stdin) != 0) {
    throw std::runtime_error("can't read stdin");
  }
  return text;
}

// False if not everything could be written, for example to a full disk.
bool print(std::FILE* stream, const std::string& text) {
  return std::fwrite(text.data(), 1, text.size(), stream) == text.size() &&
         std::fflush(stream) == 0;
}

jumpring::Date date_of(const std::tm& time) {
  std::array<char, 16> text{};
  std::strftime(text.data(), text.size(), "%Y-%m-%d", &time);
  const auto date = jumpring::Date::parse(text.data());
  if (!date) {
    throw std::runtime_error("the system clock has an impossible date");
  }
  return *date;
}

jumpring::Invocation real_invocation(int argc, const char* const* argv) {
  const auto now = std::chrono::system_clock::now();
  const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
  const std::tm local = *std::localtime(&seconds);

  std::random_device random;
  return {
      .version = JUMPRING_VERSION,
      .args = jumpring::utf8_args(argc, argv),
      .env = jumpring::utf8_env(),
      .cwd = std::filesystem::current_path(),
      .home = jumpring::home_dir(),
      .read_stdin = read_stdin,
      .root_commits = jumpring::root_commits,
      .now = now,
      .today = date_of(local),
      .time = {.hour = local.tm_hour, .minute = local.tm_min},
      .seed = (std::uint64_t{random()} << 32U) | random(),
      .stdin_is_terminal = jumpring::is_terminal(stdin),
      .stdout_is_terminal = jumpring::is_terminal(stdout),
  };
}

} // namespace

int main(int argc, char** argv) {
  try {
    jumpring::init_console();
    const jumpring::Output output = jumpring::run(real_invocation(argc, argv));
    print(stderr, output.err);
    if (!print(stdout, output.out)) {
      throw std::runtime_error("can't write to stdout");
    }
    if (output.after_print) {
      output.after_print();
    }
    return static_cast<int>(output.exit_code);
  } catch (const std::exception& error) {
    // run() handles its own failures, so this is about the lines around it,
    // such as a current directory that was deleted.
    std::fprintf(stderr, "error: %s\n", error.what());
    return static_cast<int>(jumpring::ExitCode::failed);
  }
}
