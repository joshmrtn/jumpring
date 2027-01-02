#pragma once

#include "../temp_dir.hpp"
#include "cli/run.hpp"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"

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
    jumpring::Output output = run_unprinted(std::move(args));
    if (output.after_print) {
      output.after_print();
    }
    return output;
  }

  // As if printing the output failed.
  jumpring::Output run_unprinted(std::vector<std::string> args) {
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

// Creates `paths` in `dir`: directories if they end in a slash, else files.
inline void put_files(const std::filesystem::path& dir,
                      const std::vector<std::string>& paths) {
  for (const std::string& path : paths) {
    std::filesystem::create_directories((dir / path).parent_path());
    if (!path.ends_with('/')) {
      jumpring::write_file(dir / path, "");
    }
  }
}

// Adds a project to projects.org, with a repo that jr has seen and that has
// `paths` in it. Returns the repo's directory. `digit` makes up the hash of its
// root commit, so give each project its own.
inline std::filesystem::path put_repo(const TestCli& cli,
                                      const std::string& name, char digit,
                                      const std::vector<std::string>& paths) {
  const jumpring::StoreLayout store(cli.store());
  std::filesystem::create_directories(store.cache);
  const std::string root(40, digit);
  const std::string projects = std::filesystem::exists(store.projects)
                                   ? jumpring::read_file(store.projects)
                                   : "";
  jumpring::write_file(store.projects,
                       projects + "- " + name + " :: " + root + "\n");
  std::filesystem::path repo = cli.store().parent_path() / name;
  std::filesystem::create_directories(repo / ".git");
  put_files(repo, paths);
  jumpring::remember_repo(store, {.path = repo, .roots = {root}});
  return repo;
}
