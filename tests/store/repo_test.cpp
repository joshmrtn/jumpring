#include "store/repo.hpp"

#include "../temp_dir.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"

#include <filesystem>

namespace fs = std::filesystem;
using jumpring::find_repo;
using jumpring::write_file;

TEST_CASE("find_repo walks up to the directory with .git in it") {
  const TempDir dir;
  const fs::path repo = dir.path() / u8"my répo";
  fs::create_directories(repo / ".git");
  fs::create_directories(repo / "src" / "cli");
  write_file(repo / "src" / "main.cpp", "");

  CHECK(find_repo(repo) == repo);
  CHECK(find_repo(repo / "src" / "cli") == repo);
  CHECK(find_repo(repo / "src" / "main.cpp") == repo);
  CHECK(find_repo(repo / "not" / "there" / "yet.cpp") == repo);
  // Where git runs some hooks.
  CHECK(find_repo(repo / ".git" / "hooks") == repo);
}

TEST_CASE("find_repo finds a worktree or submodule, not the repo around it") {
  const TempDir dir;
  const fs::path inner = dir.path() / "libs" / "inner";
  fs::create_directories(dir.path() / ".git");
  fs::create_directories(inner / "src");
  write_file(inner / ".git", "gitdir: ../../.git/modules/inner\n");

  CHECK(find_repo(inner / "src") == inner);
  CHECK(find_repo(dir.path() / "libs") == dir.path());
}

TEST_CASE("find_repo finds nothing outside a repo") {
  const TempDir dir;
  fs::create_directories(dir.path() / "beside" / ".git");
  CHECK_FALSE(find_repo(dir.path() / "folder").has_value());
  CHECK_FALSE(find_repo(dir.path().root_path()).has_value());
}
