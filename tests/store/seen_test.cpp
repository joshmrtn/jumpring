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

namespace fs = std::filesystem;
using jumpring::Id;
using jumpring::load_seen;
using jumpring::read_file;
using jumpring::save_seen;
using jumpring::SeenItems;
using jumpring::StoreLayout;
using jumpring::write_file;

namespace {

Id a() { return Id::parse("A4K7QZ2M").value(); }
Id b() { return Id::parse("B7QM2D9X").value(); }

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
  const SeenItems items = {{a(), 0},
                           {b(), std::numeric_limits<std::uint64_t>::max()}};
  save_seen(store.layout, "key", items, now());
  CHECK(load_seen(store.layout, "key") == items);
  CHECK(read_file(store.file()) ==
        "jumpring seen 1\nA4K7QZ2M 0\nB7QM2D9X 18446744073709551615\n");

  save_seen(store.layout, "key", {{a(), 5}}, now());
  CHECK(load_seen(store.layout, "key") == SeenItems{{a(), 5}});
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
    save_seen(store.layout, key, {{a(), ++hash}}, now());
    CHECK(load_seen(store.layout, key) == SeenItems{{a(), hash}});
  }
  REQUIRE(fs::exists(store.layout.seen));
  CHECK(store.count() == 8);
}

TEST_CASE("load_seen finds nothing in a damaged file") {
  const TestStore store;
  save_seen(store.layout, "key", {{a(), 1}}, now());
  const fs::path file = store.file();
  const std::string header = "jumpring seen 1\n";
  for (const std::string& text :
       {std::string(), std::string("jumpring seen 2\nA4K7QZ2M 1\n"),
        header + "A4K7QZ2M 1", header + "A4K7QZ2M\n", header + "A4K7QZ2M \n",
        header + "A4K7QZ2M 1x\n", header + "A4K7QZ2M -1\n", header + "A4K 1\n",
        header + "A4K7QZ2M 1\n\n"}) {
    CAPTURE(text);
    write_file(file, text);
    CHECK(load_seen(store.layout, "key").empty());
  }
  write_file(file, header + "A4K7QZ2M 1\n");
  CHECK(load_seen(store.layout, "key").size() == 1);
}

TEST_CASE("save_seen forgets keys that weren't used for 30 days") {
  const TestStore store;
  const auto age = [&](const std::string& key, std::chrono::hours hours) {
    save_seen(store.layout, key, {{a(), 1}}, now());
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
  save_seen(store.layout, "recent", {{a(), 1}}, now());
  CHECK(load_seen(store.layout, "old").size() == 1);

  save_seen(store.layout, "new", {{a(), 1}}, now());
  CHECK(load_seen(store.layout, "old").empty());
  CHECK(load_seen(store.layout, "recent").size() == 1);
  CHECK(load_seen(store.layout, "new").size() == 1);
}

TEST_CASE("seen items are only a cache: no error if they can't be saved") {
  const TestStore store;
  // A file where the directory should be.
  write_file(store.layout.seen, "");
  CHECK_NOTHROW(save_seen(store.layout, "key", {{a(), 1}}, now()));
  CHECK(load_seen(store.layout, "key").empty());
}
