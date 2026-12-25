#include "platform/platform.hpp"

#include "../temp_dir.hpp"
#include "doctest/doctest.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <ios>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;
using jumpring::DirEntry;
using jumpring::file_time;
using jumpring::FileLockPtr;
using jumpring::list_dir;
using jumpring::read_file;
using jumpring::rename_replace;
using jumpring::same_path;
using jumpring::try_lock_file;
using jumpring::write_file;

namespace {

void write(const fs::path& path, std::string_view text) {
  std::ofstream file(path, std::ios::binary);
  file << text;
  file.close();
  REQUIRE(file.good());
}

std::vector<DirEntry> sorted_list(const fs::path& dir) {
  std::vector<DirEntry> entries = list_dir(dir);
  std::ranges::sort(entries, {}, &DirEntry::name);
  return entries;
}

// False if that isn't allowed: Windows needs developer mode or an
// administrator.
bool make_symlink(const fs::path& target, const fs::path& link) {
#ifdef _WIN32 // libstdc++ doesn't support create_symlink there
  return CreateSymbolicLinkW(link.c_str(), target.c_str(),
                             SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != 0;
#else
  fs::create_symlink(target, link);
  return true;
#endif
}

// The error code `function` throws, or no error if it doesn't throw.
template <typename Function> std::error_code error_of(Function function) {
  try {
    function();
  } catch (const std::system_error& error) {
    return error.code();
  }
  return {};
}

} // namespace

TEST_CASE("read_file returns the exact bytes") {
  const TempDir dir;
  const fs::path path = dir.path() / "file";
  std::string text;
  SUBCASE("empty") {}
  SUBCASE("CRLF, Ctrl-Z and a zero byte") {
    // Windows text mode changes CRLF and stops at Ctrl-Z.
    text = std::string("a\r\nb\n\x1a\0c", 8);
  }
  SUBCASE("larger than one read") {
    for (int i = 0; i < 20'000; ++i) {
      text += std::to_string(i);
    }
  }
  write(path, text);
  // Not CHECK(a == b), which would print all of both.
  const bool same = read_file(path) == text;
  CHECK(same);
}

TEST_CASE("read_file reports what went wrong") {
  const TempDir dir;
  CHECK(error_of([&] { read_file(dir.path() / "missing"); }) ==
        std::errc::no_such_file_or_directory);
  CHECK(error_of([&] { read_file(dir.path() / "missing" / "file"); }) ==
        std::errc::no_such_file_or_directory);
  CHECK(error_of([&] { read_file(dir.path()); })); // a directory
}

TEST_CASE("write_file writes the exact bytes") {
  const TempDir dir;
  const fs::path path = dir.path() / fs::path(u8"caf\u00e9");
  std::string text;
  SUBCASE("empty") {}
  SUBCASE("LF, CRLF, Ctrl-Z and a zero byte") {
    text = std::string("a\nb\r\n\x1a\0c", 8);
  }
  SUBCASE("large") { text.assign(5'000'000, 'x'); }
  SUBCASE("over a longer file") {
    write(path, "something longer");
    text = "short";
  }
  write_file(path, text);
  const bool same = read_file(path) == text;
  CHECK(same);
}

TEST_CASE("write_file reports what went wrong") {
  const TempDir dir;
  CHECK(error_of([&] { write_file(dir.path() / "missing" / "file", "x"); }) ==
        std::errc::no_such_file_or_directory);
  CHECK(error_of([&] { write_file(dir.path(), "x"); })); // a directory
}

TEST_CASE("rename_replace moves the file, over an old one if there is one") {
  const TempDir dir;
  const fs::path from = dir.path() / "new.tmp";
  const fs::path to = dir.path() / fs::path(u8"caf\u00e9.org");
  write(from, "new");
  SUBCASE("no old file") {}
  SUBCASE("an old file") { write(to, "old"); }
  rename_replace(from, to);
  CHECK(read_file(to) == "new");
  CHECK_FALSE(fs::exists(from));
}

TEST_CASE("rename_replace reports what went wrong and changes nothing") {
  const TempDir dir;
  const fs::path file = dir.path() / "file";
  write(file, "text");
  CHECK(error_of([&] { rename_replace(dir.path() / "missing", file); }) ==
        std::errc::no_such_file_or_directory);
  CHECK(error_of([&] {
          rename_replace(file, dir.path() / "missing" / "file");
        }) == std::errc::no_such_file_or_directory);
  CHECK(read_file(file) == "text");
}

TEST_CASE("rename_replace waits for a program that has the file open") {
  const TempDir dir;
  const fs::path from = dir.path() / "new.tmp";
  const fs::path to = dir.path() / "file";
  write(from, "new");
  write(to, "old");

  // On Windows, std::ifstream doesn't share delete, so it's in the way.
  std::ifstream blocker(to);
  REQUIRE(blocker.is_open());
  const std::jthread closer([&] { // joined at the end of the test
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    blocker.close();
  });
  rename_replace(from, to);
  CHECK(read_file(to) == "new");
}

TEST_CASE("rename_replace changes nothing if the check throws") {
  const TempDir dir;
  const fs::path from = dir.path() / "new.tmp";
  const fs::path to = dir.path() / "file";
  write(from, "new");
  write(to, "old");
  CHECK_THROWS_AS(
      rename_replace(from, to, [] { throw std::runtime_error("stop"); }),
      std::runtime_error);
  CHECK(read_file(from) == "new");
  CHECK(read_file(to) == "old");
}

#ifdef _WIN32 // elsewhere, a lock doesn't stop others from reading
TEST_CASE("rename_replace waits if the check can't read a locked file") {
  const TempDir dir;
  const fs::path from = dir.path() / "new.tmp";
  const fs::path to = dir.path() / "file";
  write(from, "new");
  write(to, "old");

  FileLockPtr lock = try_lock_file(to);
  REQUIRE(lock);
  const std::jthread unlocker([&] { // joined at the end of the test
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    lock.reset();
  });
  std::string checked;
  CHECK_NOTHROW(rename_replace(from, to, [&] { checked = read_file(to); }));
  CHECK(checked == "old");
  CHECK(read_file(to) == "new");
}
#endif

TEST_CASE("a reader never sees a half-written or missing file") {
  const TempDir dir;
  const fs::path from = dir.path() / "new.tmp";
  const fs::path to = dir.path() / "file";
  // Longer than one read, so that a replacement can come between two reads.
  const std::string a(50'000, 'a');
  const std::string b(50'000, 'b');
  write(to, a);

  // Replaces the file in another thread while this one keeps reading it.
  auto writer = std::async(std::launch::async, [&] {
    for (int i = 0; i < 100; ++i) {
      write_file(from, i % 2 == 0 ? b : a);
      rename_replace(from, to);
    }
  });
  bool whole = true;
  while (writer.wait_for(std::chrono::seconds(0)) !=
         std::future_status::ready) {
    const std::string text = read_file(to);
    whole = whole && (text == a || text == b);
  }
  writer.get(); // throws what the writer threw, if it did
  CHECK(whole);
}

TEST_CASE("same_path compares whole paths") {
  CHECK(same_path("/projects/webapp", "/projects/webapp"));
  CHECK_FALSE(same_path("/projects/webapp", "/projects/web"));
  CHECK_FALSE(same_path("/projects/web", "/projects/webapp"));
  CHECK_FALSE(same_path("/projects/webapp", ""));
}

TEST_CASE("same_path ignores case only on Windows") {
#ifdef _WIN32
  const bool ignores_case = true;
#else
  const bool ignores_case = false;
#endif
  CHECK(same_path("/Projects/WebApp", "/projects/webapp") == ignores_case);
  CHECK(same_path(u8"/projects/\u00c9t\u00e9", u8"/projects/\u00e9T\u00c9") ==
        ignores_case);
  // Never the same letter, whatever the case.
  CHECK_FALSE(same_path(u8"/projects/\u00e9t\u00e9", "/projects/ete"));
}

#ifdef _WIN32 // elsewhere, a backslash is part of a name
TEST_CASE("same_path takes either slash on Windows") {
  CHECK(same_path("C:/Projects/webapp", "c:\\projects\\webapp"));
  CHECK(same_path("//server/share/webapp", "\\\\SERVER\\share\\webapp"));
}

TEST_CASE("same_path tells directories apart where Windows does") {
  const TempDir dir;
  const fs::path upper = dir.path() / "Repo";
  const fs::path lower = dir.path() / "repo";

  fs::create_directory(upper);
  CHECK(same_path(upper, lower)); // two spellings of one directory
  fs::remove(upper);

  // From here on, names in `dir` that differ in case are different names.
  const jumpring::ProcessResult result =
      jumpring::run_process("fsutil", {"file", "setCaseSensitiveInfo",
                                       dir.path().string(), "enable"});
  if (result.exit_code != 0) {
    MESSAGE("skipped the rest, no case-sensitive directories here: ",
            result.output);
    return;
  }
  fs::create_directory(upper);
  CHECK_FALSE(same_path(upper, lower)); // only one exists
  fs::create_directory(lower);
  CHECK_FALSE(same_path(upper, lower));
  CHECK(same_path(lower, lower));
}
#endif

TEST_CASE("list_dir returns the files with their sizes") {
  const TempDir dir;
  CHECK(list_dir(dir.path()).empty());

  write(dir.path() / "a.org", "12345");
  write(dir.path() / "b.org", "");
  write(dir.path() / fs::path(u8"caf\u00e9.org"), "1");
  fs::create_directory(dir.path() / "subdirectory");

  const std::vector<DirEntry> entries = sorted_list(dir.path());
  REQUIRE(entries.size() == 3);
  CHECK(entries[0].name == "a.org");
  CHECK(entries[0].size == 5);
  CHECK(entries[1].name == "b.org");
  CHECK(entries[1].size == 0);
  CHECK(entries[2].name == "caf\xc3\xa9.org");
  CHECK(entries[2].size == 1);
}

TEST_CASE("list_dir's mtime changes only when the file does") {
  const TempDir dir;
  const fs::path path = dir.path() / "a.org";
  write(path, "12345");
  const auto before = list_dir(dir.path()).at(0).mtime;
  read_file(path);
  CHECK(list_dir(dir.path()).at(0).mtime == before);

  // Set by hand: two writes in a row can get the same time. By seconds:
  // libstdc++ drops the fraction on Windows.
  fs::last_write_time(path,
                      fs::last_write_time(path) + std::chrono::seconds(2));
  CHECK(list_dir(dir.path()).at(0).mtime > before);
}

TEST_CASE("file_time counts like list_dir's mtime") {
  const TempDir dir;
  const auto now = std::chrono::system_clock::now();
  write(dir.path() / "a.org", "12345");
  const auto mtime = list_dir(dir.path()).at(0).mtime;
  // Some room, since the clock for files can be a bit behind.
  CHECK(mtime > file_time(now - std::chrono::seconds(3)));
  CHECK(mtime < file_time(now + std::chrono::minutes(1)));
}

TEST_CASE("list_dir describes the file that a symlink points to") {
  const TempDir dir;
  const TempDir elsewhere;
  const fs::path target = elsewhere.path() / "target";
  write(target, "12345");
  if (!make_symlink(target, dir.path() / "a.org")) {
    MESSAGE("skipped: this user can't create symlinks");
    return;
  }
  REQUIRE(make_symlink(elsewhere.path() / "missing", dir.path() / "b.org"));

  const std::vector<DirEntry> entries = list_dir(dir.path());
  REQUIRE(entries.size() == 1); // not the one that points to nothing
  CHECK(entries[0].name == "a.org");
  CHECK(entries[0].size == 5);
  CHECK(entries[0].mtime == list_dir(elsewhere.path()).at(0).mtime);
}

TEST_CASE("list_dir reports what went wrong") {
  const TempDir dir;
  write(dir.path() / "file", "");
  CHECK(error_of([&] { list_dir(dir.path() / "missing"); }) ==
        std::errc::no_such_file_or_directory);
  CHECK(error_of([&] { list_dir(dir.path() / "file"); })); // not a directory
}

TEST_CASE("only one at a time can lock a file") {
  const TempDir dir;
  const fs::path path = dir.path() / "lock";
  FileLockPtr first = try_lock_file(path); // creates the file
  REQUIRE(first);
  CHECK_FALSE(try_lock_file(path));
  CHECK_FALSE(try_lock_file(path)); // the failed try didn't release it

  SUBCASE("until it's released") {
    first.reset();
    CHECK(try_lock_file(path));
    CHECK(fs::exists(path));
  }
  SUBCASE("also after the lock moves to another variable") {
    const FileLockPtr second = std::move(first);
    CHECK_FALSE(try_lock_file(path));
  }
  SUBCASE("but other files can still be locked") {
    CHECK(try_lock_file(dir.path() / "other"));
  }
}

TEST_CASE("try_lock_file reports what went wrong") {
  const TempDir dir;
  CHECK(error_of([&] { try_lock_file(dir.path() / "missing" / "lock"); }) ==
        std::errc::no_such_file_or_directory);
  CHECK(error_of([&] { try_lock_file(dir.path()); })); // a directory
}
