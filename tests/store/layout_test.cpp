#include "store/layout.hpp"

#include "../temp_dir.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/lock.hpp"

#include <chrono>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace fs = std::filesystem;
using jumpring::create_store;
using jumpring::StoreLayout;
using jumpring::write_file;
using jumpring::WriteLock;

namespace {

// Unlike read_file, doesn't end the test if the file is missing.
std::string content(const fs::path& file) {
  return fs::exists(file) ? jumpring::read_file(file) : "(missing)";
}

} // namespace

TEST_CASE("create_store creates everything") {
  const TempDir dir;
  // The parent directory doesn't exist either.
  const fs::path root = dir.path() / "parent" / fs::path(u8"caf\u00e9");
  const StoreLayout store(root);
  create_store(store);

  CHECK(fs::is_directory(root / "items"));
  CHECK(fs::is_directory(root / ".cache"));
  CHECK(content(root / "projects.org") == "#+JR_FORMAT: 1\n");
  CHECK(content(root / ".gitignore") == "/.cache/\n");
  CHECK(content(root / ".gitattributes") ==
        "* text eol=lf\nitems/*.org merge=union\n"
        "projects.org merge=union\n");
}

#ifndef _WIN32 // Windows has no permission bits like these
TEST_CASE("create_store makes a new store private") {
  const TempDir dir;
  const fs::path root = dir.path() / "parent" / "store";
  create_store(StoreLayout(root));
  CHECK(fs::status(root).permissions() == fs::perms::owner_all);
}

TEST_CASE("create_store leaves an existing directory's permissions alone") {
  const TempDir dir;
  // 0755: other users can look, but not change anything.
  const fs::perms open_to_all = fs::perms::owner_all | fs::perms::group_read |
                                fs::perms::group_exec | fs::perms::others_read |
                                fs::perms::others_exec;
  fs::permissions(dir.path(), open_to_all);
  create_store(StoreLayout(dir.path()));
  CHECK(fs::status(dir.path()).permissions() == open_to_all);
}

TEST_CASE("create_store makes .cache private in a store that's open to all") {
  const TempDir dir;
  const StoreLayout store(dir.path()); // the directory exists, as in a clone
  create_store(store);
  CHECK(fs::status(store.cache).permissions() == fs::perms::owner_all);
}
#endif

TEST_CASE("create_store leaves a complete store's files alone") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  write_file(store.projects, "#+JR_FORMAT: 1\n* a project\n");
  write_file(store.gitignore, "edited");
  // There's no .gitattributes: the user deleted it.
  create_store(store);

  CHECK(content(store.projects) == "#+JR_FORMAT: 1\n* a project\n");
  CHECK(content(store.gitignore) == "edited");
  CHECK_FALSE(fs::exists(store.gitattributes));
  // As in a fresh git clone, the directories were missing.
  CHECK(fs::is_directory(store.items));
  CHECK(fs::is_directory(store.cache));
}

TEST_CASE("create_store finishes a store that's half there") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  write_file(store.gitignore, "edited");
  create_store(store);

  CHECK(content(store.gitignore) == "edited");
  CHECK(fs::exists(store.gitattributes));
  CHECK(content(store.projects) == "#+JR_FORMAT: 1\n");
}

TEST_CASE("create_store doesn't need the lock for a complete store") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  fs::create_directory(store.cache);
  write_file(store.projects, "#+JR_FORMAT: 1\n");
  const WriteLock lock(store.lock);
  CHECK_NOTHROW(create_store(store)); // would throw that the store is busy
}

TEST_CASE("create_store keeps what another process creates meanwhile") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  fs::create_directory(store.cache);
  std::optional<WriteLock> other(std::in_place, store.lock);

  auto creating = std::async(std::launch::async, [&] { create_store(store); });
  // Time for it to see that projects.org is missing, and wait for the lock.
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  write_file(store.projects, "#+JR_FORMAT: 1\n* a project\n");
  other.reset();
  creating.get(); // throws what create_store threw, if it did

  CHECK(content(store.projects) == "#+JR_FORMAT: 1\n* a project\n");
  CHECK_FALSE(fs::exists(store.gitignore)); // the store was complete by then
}
