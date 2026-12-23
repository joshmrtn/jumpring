#include "platform/platform.hpp"

#include "doctest/doctest.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <ios>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;
using jumpring::DirEntry;
using jumpring::list_dir;
using jumpring::read_file;

namespace {

// A new, empty directory, deleted with its contents at the end of the test.
class TempDir {
public:
  TempDir()
      : root_(fs::temp_directory_path() /
              ("jumpring-test-" + std::to_string(std::random_device{}()))) {
    REQUIRE(fs::create_directory(root_)); // false if it already exists
  }
  ~TempDir() {
    std::error_code ignored;
    fs::remove_all(root_, ignored);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;

  [[nodiscard]] const fs::path& path() const { return root_; }

private:
  fs::path root_;
};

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

TEST_CASE("list_dir reports what went wrong") {
  const TempDir dir;
  write(dir.path() / "file", "");
  CHECK(error_of([&] { list_dir(dir.path() / "missing"); }) ==
        std::errc::no_such_file_or_directory);
  CHECK(error_of([&] { list_dir(dir.path() / "file"); })); // not a directory
}
