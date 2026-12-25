#include "store/path_cache.hpp"

#include "../temp_dir.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

using jumpring::known_roots;
using jumpring::KnownRepo;
using jumpring::load_path_cache;
using jumpring::parse_path_cache;
using jumpring::read_file;
using jumpring::remember_repo;
using jumpring::StoreLayout;
using jumpring::write_file;
using jumpring::write_path_cache;

namespace {

using Repos = std::vector<KnownRepo>;
using Roots = std::vector<std::string>;

constexpr std::string_view header = "jumpring paths 1\n";

std::string hash(char digit) { return std::string().append(40, digit); }

// The line of a repo in the file.
std::string line(const std::string& roots, const std::string& path) {
  return roots + '\t' + path + '\0' + '\n';
}

KnownRepo webapp() {
  return {.path = "/projects/webapp", .roots = {hash('a')}};
}
KnownRepo docs() {
  return {.path = "/projects/My Docs", .roots = {hash('b'), hash('c')}};
}

} // namespace

TEST_CASE("write_path_cache writes one line per repo") {
  CHECK(write_path_cache({}) == header);
  CHECK(write_path_cache(Repos{webapp(), docs()}) ==
        std::string(header) + line(hash('a'), "/projects/webapp") +
            line(hash('b') + " " + hash('c'), "/projects/My Docs"));
}

TEST_CASE("parse_path_cache reads what write_path_cache wrote") {
  const Repos repos = {
      webapp(),
      docs(),
      {.path = "/no commits", .roots = {}},
      {.path = "/sha256", .roots = {std::string(64, 'd')}},
      {.path = "/a\tb\nc", .roots = {hash('e')}},
      {.path = u8"/\u00c9t\u00e9/\U0001F980", .roots = {hash('f')}},
      {.path = "//server/share/x", .roots = {hash('1')}},
  };
  CHECK(parse_path_cache(write_path_cache(repos)) == repos);
  CHECK(parse_path_cache(write_path_cache({})) == Repos{});
}

TEST_CASE("parse_path_cache rejects another version") {
  CHECK_FALSE(parse_path_cache(""));
  CHECK_FALSE(parse_path_cache("jumpring paths 2\n"));
}

TEST_CASE("parse_path_cache rejects a cache that was cut off") {
  const std::string text = write_path_cache(Repos{webapp(), docs()});
  const std::size_t first_end = write_path_cache(Repos{webapp()}).size();
  for (std::size_t size = 0; size < text.size(); ++size) {
    if (size != header.size() && size != first_end) { // those are whole lines
      CAPTURE(size);
      CHECK_FALSE(parse_path_cache(text.substr(0, size)));
    }
  }
}

TEST_CASE("parse_path_cache rejects damaged lines") {
  std::string damaged;
  SUBCASE("no tab") { damaged = hash('a') + std::string("\0\n", 2); }
  SUBCASE("no path") { damaged = line(hash('a'), ""); }
  SUBCASE("not a hash") { damaged = line("abc", "/x"); }
  SUBCASE("two spaces") { damaged = line(hash('a') + "  " + hash('b'), "/x"); }
  SUBCASE("a space at the end") { damaged = line(hash('a') + " ", "/x"); }
  SUBCASE("no newline") { damaged = hash('a') + "\t/x" + '\0' + "\r\n"; }
#ifdef _WIN32 // elsewhere, a path can have any bytes
  SUBCASE("not UTF-8") { damaged = line(hash('a'), "/\xff"); }
#endif
  CHECK_FALSE(parse_path_cache(std::string(header) + damaged));
  CHECK_FALSE(
      parse_path_cache(std::string(header) + damaged + line(hash('b'), "/y")));
}

TEST_CASE("known_roots finds a repo by its path") {
  const Repos repos = {webapp(), docs()};
  CHECK(known_roots(repos, "/projects/My Docs") == docs().roots);
  CHECK_FALSE(known_roots(repos, "/projects"));
  CHECK_FALSE(known_roots({}, "/projects/webapp"));
#ifdef _WIN32
  CHECK(known_roots(repos, "\\Projects\\WEBAPP") == webapp().roots);
#else
  CHECK_FALSE(known_roots(repos, "/Projects/WEBAPP"));
#endif
}

TEST_CASE("remember_repo adds a repo, or replaces what was known") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  std::filesystem::create_directory(store.cache);
  remember_repo(store, webapp());
  remember_repo(store, docs());
  CHECK(load_path_cache(store) == Repos{webapp(), docs()});

  const KnownRepo rewritten = {.path = webapp().path, .roots = {hash('d')}};
  remember_repo(store, rewritten);
  CHECK(load_path_cache(store) == Repos{docs(), rewritten});
}

#ifdef _WIN32
TEST_CASE("remember_repo keeps one entry for two spellings on Windows") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  std::filesystem::create_directory(store.cache);
  remember_repo(store, webapp());
  const KnownRepo other = {.path = "\\PROJECTS\\webapp", .roots = {hash('d')}};
  remember_repo(store, other);
  CHECK(load_path_cache(store) == Repos{other});
}

TEST_CASE("remember_repo skips a path that isn't valid Unicode") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  std::filesystem::create_directory(store.cache);
  remember_repo(store, webapp());
  const std::wstring half(1, wchar_t{0xD800}); // half of a surrogate pair
  CHECK_NOTHROW(remember_repo(
      store, {.path = L"/projects/" + half, .roots = {hash('d')}}));
  CHECK(load_path_cache(store) == Repos{webapp()});
}
#endif

TEST_CASE("remember_repo writes nothing if nothing changed") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  std::filesystem::create_directory(store.cache);
  remember_repo(store, webapp());
  const auto old_time =
      std::filesystem::file_time_type::clock::now() - std::chrono::hours(1);
  std::filesystem::last_write_time(store.paths, old_time);
  const auto before = std::filesystem::last_write_time(store.paths);

  remember_repo(store, webapp());
  CHECK(std::filesystem::last_write_time(store.paths) == before);
  remember_repo(store, docs());
  CHECK(std::filesystem::last_write_time(store.paths) != before);
}

TEST_CASE("remember_repo forgets where a moved repo was, but not a clone") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  std::filesystem::create_directory(store.cache);
  const KnownRepo clone = {.path = dir.path() / "clone", .roots = {hash('a')}};
  std::filesystem::create_directories(clone.path / ".git");
  const KnownRepo moved = {.path = dir.path() / "moved", .roots = {hash('a')}};

  remember_repo(store, clone);
  remember_repo(store, webapp()); // isn't there, and has the same roots
  remember_repo(store, docs());   // isn't there, but it's another repo
  remember_repo(store, moved);
  CHECK(load_path_cache(store) == Repos{clone, docs(), moved});
}

#ifdef _WIN32 // elsewhere, a lock doesn't keep others from reading
TEST_CASE("remember_repo keeps a cache that can't be read just now") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  std::filesystem::create_directory(store.cache);
  remember_repo(store, webapp());

  // Locked by a program that would let the file be replaced.
  HANDLE file =
      CreateFileW(store.paths.c_str(), GENERIC_READ,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  REQUIRE(file != INVALID_HANDLE_VALUE);
  REQUIRE(LockFile(file, 0, 0, 1, 0) != 0);
  remember_repo(store, docs());
  CloseHandle(file);
  CHECK(load_path_cache(store) == Repos{webapp()});
}
#endif

TEST_CASE("a damaged path cache counts as missing, and is replaced") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  std::filesystem::create_directory(store.cache);
  CHECK(load_path_cache(store).empty());
  write_file(store.paths, write_path_cache(Repos{docs()}) + "damaged\n");
  CHECK(load_path_cache(store).empty());

  remember_repo(store, webapp());
  CHECK(read_file(store.paths) == write_path_cache(Repos{webapp()}));
}

TEST_CASE("the path cache never fails because of its file") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  SUBCASE("no .cache directory") {
    CHECK_NOTHROW(remember_repo(store, webapp()));
    CHECK_FALSE(std::filesystem::exists(store.paths));
  }
  SUBCASE("a directory in its place") {
    std::filesystem::create_directories(store.paths);
    CHECK_NOTHROW(remember_repo(store, webapp()));
  }
  CHECK(load_path_cache(store).empty());
}
