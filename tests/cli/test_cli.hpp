#pragma once

#include "../temp_dir.hpp"
#include "cli/run.hpp"
#include "platform/platform.hpp"
#include "store/layout.hpp"

#include <chrono>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

// Runs commands in-process, in a world that's the same every time: it's always
// Sunday 2026-12-20, 09:12 (UTC), and JR_DIR is a directory that doesn't exist
// yet. Change `invocation` for anything else.
class TestCli {
public:
  jumpring::Output run(std::vector<std::string> args) {
    invocation.args = std::move(args);
    return jumpring::run(invocation);
  }

  // Where JR_DIR points, unless a test changes it.
  [[nodiscard]] std::filesystem::path store() const {
    return dir_.path() / "store";
  }

private:
  TempDir dir_; // before `invocation`, which uses it

public:
  jumpring::Invocation invocation{
      .version = "abc1234",
      .args = {},
      .env = {{"JR_DIR", store().string()}},
      .cwd = dir_.path(),
      .home = dir_.path() / "home",
      .read_stdin = [] { return std::string(); },
      .root_commits =
          [](const std::filesystem::path&) {
            return std::vector<std::string>();
          },
      .now = std::chrono::sys_days(std::chrono::year(2026) / 12 / 20) +
             std::chrono::hours(9) + std::chrono::minutes(12),
      .today = jumpring::Date::parse("2026-12-20").value(),
      .time = {.hour = 9, .minute = 12},
      .seed = 1,
  };
};

// Writes an item file by hand, and returns its text. `heading` is all that
// follows the star, and `properties` are whole lines.
inline std::string put(const TestCli& cli, const std::string& id,
                       const std::string& heading,
                       const std::string& properties = "") {
  const std::filesystem::path items = jumpring::StoreLayout(cli.store()).items;
  std::filesystem::create_directories(items);
  std::string text = "#+TODO: TODO | DONE DROPPED\n* " + heading +
                     "\n:PROPERTIES:\n:JR_ID:    " + id + "\n" + properties +
                     ":END:\n";
  jumpring::write_file(items / (id + ".org"), text);
  return text;
}
