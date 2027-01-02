#include "store/seen.hpp"

#include "../temp_dir.hpp"
#include "core/id.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;
using jumpring::add_seen;
using jumpring::forget_context;
using jumpring::Id;
using jumpring::load_seen;
using jumpring::read_file;
using jumpring::save_seen;
using jumpring::SeenItem;
using jumpring::SeenItems;
using jumpring::StoreLayout;
using jumpring::update_seen;
using jumpring::write_file;

namespace {

Id a() { return Id::parse("A4K7QZ2M").value(); }
Id b() { return Id::parse("B7QM2D9X").value(); }

SeenItem known(std::uint64_t hash) { return {.hash = hash}; }
SeenItem in_context(std::uint64_t hash) {
  return {.hash = hash, .in_context = true};
}

std::chrono::system_clock::time_point now() {
  return std::chrono::system_clock::now();
}

// A store with only what the seen-sets need.
struct TestStore {
  TempDir dir;
  StoreLayout layout{dir.path()};
  TestStore() { fs::create_directory(layout.cache); }

  // The only file with a seen-set.
  [[nodiscard]] fs::path file() const {
    REQUIRE(fs::exists(layout.seen));
    REQUIRE(count() == 1);
    return fs::directory_iterator(layout.seen)->path();
  }
  [[nodiscard]] std::ptrdiff_t count() const {
    return std::distance(fs::directory_iterator(layout.seen),
                         fs::directory_iterator());
  }
};

} // namespace

TEST_CASE("load_seen reads what save_seen saved") {
  const TestStore store;
  CHECK(load_seen(store.layout, "key").empty());
  const SeenItems items = {
      {a(), known(0)},
      {b(), in_context(std::numeric_limits<std::uint64_t>::max())}};
  save_seen(store.layout, "key", items, now());
  CHECK(load_seen(store.layout, "key") == items);
  CHECK(read_file(store.file()) == "jumpring seen 2\nA4K7QZ2M 0\nB7QM2D9X "
                                   "18446744073709551615 in-context\n");

  save_seen(store.layout, "key", {{a(), known(5)}}, now());
  CHECK(load_seen(store.layout, "key") == SeenItems{{a(), known(5)}});
}

TEST_CASE("each key has its own seen items, whatever is in it") {
  const TestStore store;
  const std::string long_key(5000, 'x');
  std::uint64_t hash = 0;
  for (const std::string& key :
       {std::string("key"), std::string("KEY"), std::string("../key"),
        std::string("a/b\\c:d"), std::string("nul"), std::string("x\ny"),
        long_key, long_key + "y"}) {
    CAPTURE(key);
    CHECK(load_seen(store.layout, key).empty());
    save_seen(store.layout, key, {{a(), known(++hash)}}, now());
    CHECK(load_seen(store.layout, key) == SeenItems{{a(), known(hash)}});
  }
  REQUIRE(fs::exists(store.layout.seen));
  CHECK(store.count() == 8);
}

TEST_CASE("load_seen finds nothing in a damaged file") {
  const TestStore store;
  save_seen(store.layout, "key", {{a(), known(1)}}, now());
  const fs::path file = store.file();
  const std::string header = "jumpring seen 2\n";
  for (const std::string& text :
       {std::string(), std::string("jumpring seen 1\nA4K7QZ2M 1\n"),
        header + "A4K7QZ2M 1", header + "A4K7QZ2M\n", header + "A4K7QZ2M \n",
        header + "A4K7QZ2M 1x\n", header + "A4K7QZ2M -1\n", header + "A4K 1\n",
        header + "A4K7QZ2M 1\n\n", header + "A4K7QZ2M in-context\n",
        header + "A4K7QZ2M 1 context\n"}) {
    CAPTURE(text);
    write_file(file, text);
    CHECK(load_seen(store.layout, "key").empty());
  }
  write_file(file, header + "A4K7QZ2M 1\n");
  CHECK(load_seen(store.layout, "key").size() == 1);
}

TEST_CASE("add_seen keeps what was seen before") {
  const TestStore store;
  add_seen(store.layout, "key", {{a(), known(1)}}, now());
  add_seen(store.layout, "key", {{b(), known(2)}}, now());
  add_seen(store.layout, "key", {{a(), known(3)}}, now());
  CHECK(load_seen(store.layout, "key") ==
        SeenItems{{a(), known(3)}, {b(), known(2)}});
}

TEST_CASE("update_seen only changes the version, and only from the old one") {
  const TestStore store;
  const SeenItems items = {{a(), in_context(1)}, {b(), known(2)}};
  save_seen(store.layout, "key", items, now());
  update_seen(store.layout, "key", {{a(), {.old_hash = 7, .new_hash = 8}}},
              now());
  CHECK(load_seen(store.layout, "key") == items);
  update_seen(store.layout, "key",
              {{a(), {.old_hash = 1, .new_hash = 3}},
               {b(), {.old_hash = 2, .new_hash = 4}}},
              now());
  CHECK(load_seen(store.layout, "key") ==
        SeenItems{{a(), in_context(3)}, {b(), known(4)}});
  update_seen(store.layout, "new", {{a(), {.old_hash = 1, .new_hash = 2}}},
              now());
  CHECK(load_seen(store.layout, "new").empty());
}

TEST_CASE("forget_context keeps the items, but not in the context") {
  const TestStore store;
  forget_context(store.layout, "key", now());
  CHECK_FALSE(fs::exists(store.layout.seen)); // nothing to write
  save_seen(store.layout, "key", {{a(), in_context(1)}, {b(), known(2)}},
            now());
  save_seen(store.layout, "other", {{a(), in_context(1)}}, now());
  forget_context(store.layout, "key", now());
  CHECK(load_seen(store.layout, "key") ==
        SeenItems{{a(), known(1)}, {b(), known(2)}});
  CHECK(load_seen(store.layout, "other") == SeenItems{{a(), in_context(1)}});
}

TEST_CASE("add_seen loses nothing if several processes do it at once") {
  const TestStore store;
  const std::string digits = "0123456789";
  std::vector<std::thread> threads;
  for (const char thread : std::string("ABCD")) {
    threads.emplace_back([&, thread] {
      for (const char digit : digits) {
        const std::string id = std::string() + thread + digit + "000000";
        add_seen(store.layout, "key", {{Id::parse(id).value(), known(1)}},
                 now());
      }
    });
  }
  for (std::thread& thread : threads) {
    thread.join();
  }
  CHECK(load_seen(store.layout, "key").size() == 40);
}

#ifdef _WIN32
TEST_CASE("add_seen leaves a file alone that it can't read") {
  const TestStore store;
  save_seen(store.layout, "key", {{a(), known(1)}}, now());
  // Locked by a program that would let the file be replaced.
  HANDLE file =
      CreateFileW(store.file().c_str(), GENERIC_READ,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  REQUIRE(file != INVALID_HANDLE_VALUE);
  REQUIRE(LockFile(file, 0, 0, 1, 0) != 0);
  add_seen(store.layout, "key", {{b(), known(2)}}, now());
  CloseHandle(file);
  CHECK(load_seen(store.layout, "key") == SeenItems{{a(), known(1)}});
}

TEST_CASE("forget_context deletes a file that it can't read") {
  const TestStore store;
  save_seen(store.layout, "key", {{a(), in_context(1)}}, now());
  HANDLE file =
      CreateFileW(store.file().c_str(), GENERIC_READ,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  REQUIRE(file != INVALID_HANDLE_VALUE);
  REQUIRE(LockFile(file, 0, 0, 1, 0) != 0);
  forget_context(store.layout, "key", now());
  CloseHandle(file);
  CHECK(load_seen(store.layout, "key").empty());
}
#endif

TEST_CASE("save_seen forgets keys that weren't used for 30 days") {
  const TestStore store;
  const auto age = [&](const std::string& key, std::chrono::hours hours) {
    save_seen(store.layout, key, {{a(), known(1)}}, now());
    for (const auto& entry : fs::directory_iterator(store.layout.seen)) {
      if (entry.last_write_time() >
          fs::file_time_type::clock::now() - std::chrono::hours(1)) {
        fs::last_write_time(entry.path(), entry.last_write_time() - hours);
      }
    }
  };
  // The old one last: saving another new key would already delete it.
  age("recent", std::chrono::hours(24 * 29));
  age("old", std::chrono::hours(24 * 31));
  REQUIRE(load_seen(store.layout, "old").size() == 1);

  // Not for a key that's there already, so that most runs don't list them.
  save_seen(store.layout, "recent", {{a(), known(1)}}, now());
  CHECK(load_seen(store.layout, "old").size() == 1);

  save_seen(store.layout, "new", {{a(), known(1)}}, now());
  CHECK(load_seen(store.layout, "old").empty());
  CHECK(load_seen(store.layout, "recent").size() == 1);
  CHECK(load_seen(store.layout, "new").size() == 1);
}

TEST_CASE("seen items are only a cache: no error if they can't be saved") {
  const TestStore store;
  // A file where the directory should be.
  write_file(store.layout.seen, "");
  CHECK_NOTHROW(save_seen(store.layout, "key", {{a(), known(1)}}, now()));
  CHECK(load_seen(store.layout, "key").empty());
}
