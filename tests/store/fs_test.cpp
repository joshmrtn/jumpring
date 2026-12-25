#include "store/fs.hpp"

#include "../temp_dir.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"

#include <filesystem>
#include <future>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;
using jumpring::atomic_write;
using jumpring::read_file;
using jumpring::read_if_exists;
using jumpring::write_file;

TEST_CASE("read_if_exists is only empty for a missing file") {
  const TempDir dir;
  const fs::path file = dir.path() / "file";
  CHECK(read_if_exists(file).empty());
  write_file(file, "text");
  CHECK(read_if_exists(file) == "text");
  CHECK_THROWS_AS(read_if_exists(dir.path()), std::system_error);
}

TEST_CASE("atomic_write creates or replaces the file") {
  const TempDir dir;
  const TempDir temp;
  const fs::path file = dir.path() / "file";
  SUBCASE("no old file") {}
  SUBCASE("an old file") { write_file(file, "something longer"); }
  const std::string text("a\r\nb\n\x1a\0c", 8);
  atomic_write(file, text, temp.path());
  REQUIRE(fs::exists(file));
  CHECK(read_file(file) == text);
  CHECK(fs::is_empty(temp.path()));
}

#ifndef _WIN32 // Windows has no permission bits like these
TEST_CASE("atomic_write keeps the old file's permissions") {
  const TempDir dir;
  const TempDir temp;
  const fs::path file = dir.path() / "file";
  write_file(file, "old");
  fs::perms perms = fs::perms::owner_read | fs::perms::owner_write;
  SUBCASE("private") {}
  SUBCASE("more open than the umask leaves a new file") {
    perms |= fs::perms::group_read | fs::perms::group_write |
             fs::perms::others_read | fs::perms::others_write;
  }
  SUBCASE("read-only") { perms = fs::perms::owner_read; }
  fs::permissions(file, perms);
  atomic_write(file, "new", temp.path());
  CHECK(read_file(file) == "new");
  CHECK(fs::status(file).permissions() == perms);
}
#endif

TEST_CASE("atomic_write leaves the old file alone when it can't write") {
  const TempDir dir;
  const fs::path file = dir.path() / "file";
  write_file(file, "old");
  CHECK_THROWS_AS(atomic_write(file, "new", dir.path() / "missing"),
                  std::system_error);
  CHECK(read_file(file) == "old");
}

TEST_CASE("atomic_write cleans up when it can't rename") {
  const TempDir dir;
  const TempDir temp;
  CHECK_THROWS_AS(
      atomic_write(dir.path() / "missing" / "file", "new", temp.path()),
      std::system_error);
  CHECK(fs::is_empty(temp.path()));
}

TEST_CASE("atomic_write can run several times at once") {
  const TempDir dir;
  const TempDir temp;

  // Each writes its own file and one they share. If two used the same
  // temporary file, one's text could end up in the other's file.
  const fs::path shared = dir.path() / "shared";
  std::vector<std::future<bool>> writers;
  writers.reserve(4);
  for (int writer = 0; writer < 4; ++writer) {
    writers.push_back(std::async(std::launch::async, [&, writer] {
      const fs::path own = dir.path() / std::to_string(writer);
      const std::string text(5'000, static_cast<char>('a' + writer));
      bool same = true;
      for (int i = 0; i < 20; ++i) {
        atomic_write(own, text, temp.path());
        atomic_write(shared, text, temp.path());
        same = same && fs::exists(own) && read_file(own) == text;
      }
      return same;
    }));
  }
  for (std::future<bool>& writer : writers) {
    CHECK(writer.get()); // throws what the writer threw, if it did
  }
  REQUIRE(fs::exists(shared));
  const std::string text = read_file(shared);
  CHECK(text == std::string(5'000, text.at(0)));
  CHECK(fs::is_empty(temp.path()));
}
