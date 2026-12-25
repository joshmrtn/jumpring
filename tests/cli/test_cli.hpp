#pragma once

#include "../temp_dir.hpp"
#include "cli/run.hpp"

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
      .args = {},
      .env = {{"JR_DIR", store().string()}},
      .cwd = dir_.path(),
      .home = dir_.path() / "home",
      .read_stdin = [] { return std::string(); },
      .now = std::chrono::sys_days(std::chrono::year(2026) / 12 / 20) +
             std::chrono::hours(9) + std::chrono::minutes(12),
      .today = jumpring::Date::parse("2026-12-20").value(),
      .time = {.hour = 9, .minute = 12},
      .seed = 1,
  };
};
