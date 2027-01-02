#include "store/index.hpp"

#include "../temp_dir.hpp"
#include "core/file_path.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/timestamp.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using jumpring::FilePath;
using jumpring::Id;
using jumpring::IndexEntry;
using jumpring::Item;
using jumpring::Kind;
using jumpring::load_index;
using jumpring::parse_index;
using jumpring::save_index;
using jumpring::Status;
using jumpring::StoreLayout;
using jumpring::Timestamp;
using jumpring::write_file;
using jumpring::write_index;

namespace {

using Entries = std::vector<IndexEntry>;

Id a() { return Id::parse("A4K7QZ2M").value(); }
Id b() { return Id::parse("B7QM2D9X").value(); }

// An item with every value that the index keeps.
Item full_item() {
  return {.id = a(),
          .title = "Fix the parser",
          .status = Status::todo,
          .kind = Kind::todo,
          .priority = 1,
          .scheduled = Timestamp::parse("<2026-12-22 Tue 09:00-10:30 +1w -3d>"),
          .deadline = Timestamp::parse("<2026-12-24 Thu>"),
          .closed = Timestamp::parse("[2026-12-23 Wed 10:00]"),
          .created = Timestamp::parse("[2026-12-20 Sun 09:12]"),
          .last_repeat = Timestamp::parse("[2026-12-21 Mon 08:00]"),
          .author = "claude",
          .summary = "It drops the last line",
          .needs = {b(), Id::parse("C0000000").value()},
          .projects = {"jumpring", "my notes"},
          .files = {FilePath::parse("infra:src/auth/").value(),
                    FilePath::parse("\"~/my file.txt\"").value()}};
}

constexpr std::string_view full_line =
    "A4K7QZ2M\t-5\t321\t18446744073709551615\ttodo\ttodo\t1\t[2026-12-20 Sun "
    "09:12]\t"
    "<2026-12-22 Tue 09:00-10:30 +1w -3d>\t<2026-12-24 Thu>\t"
    "[2026-12-23 Wed 10:00]\t[2026-12-21 Mon 08:00]\tclaude\t"
    "B7QM2D9X C0000000\tjumpring \"my notes\"\t"
    "infra:src/auth/ \"~/my file.txt\"\tFix the parser\t"
    "It drops the last line\n";

constexpr std::string_view small_line =
    "B7QM2D9X\t7\t60\t88\tnone\tnote\t\t\t\t\t\t\t\t\t\t\tA note\t\n";

constexpr std::string_view header = "jumpring index 3\n";

// An index with these lines.
std::string index_with(const std::vector<std::string_view>& lines) {
  std::string result(header);
  for (const std::string_view line : lines) {
    result += line;
  }
  return result;
}

// `text` with the first `from` in it replaced.
std::string replaced(std::string text, std::string_view from,
                     std::string_view to) {
  const std::size_t pos = text.find(from);
  REQUIRE(pos != text.npos);
  return text.replace(pos, from.size(), to);
}

// The item after writing it to an index and reading it back.
Item read_back(const Item& item) {
  const std::string text = write_index(Entries{{.item = item}});
  const std::optional<Entries> entries = parse_index(text);
  REQUIRE(entries);
  REQUIRE(entries->size() == 1);
  return entries->front().item;
}

} // namespace

TEST_CASE("write_index writes one line per item") {
  const Entries entries{{.mtime = -5,
                         .size = 321,
                         .hash = std::numeric_limits<std::uint64_t>::max(),
                         .item = full_item()},
                        {.mtime = 7,
                         .size = 60,
                         .hash = 88,
                         .item = {.id = b(), .title = "A note"}}};
  CHECK(write_index(entries) == index_with({full_line, small_line}));
  CHECK(write_index({}) == header);
}

TEST_CASE("parse_index reads what write_index wrote") {
  const std::optional<Entries> entries =
      parse_index(index_with({full_line, small_line}));
  REQUIRE(entries);
  REQUIRE(entries->size() == 2);
  CHECK(entries->at(0).mtime == -5);
  CHECK(entries->at(0).size == 321);
  CHECK(entries->at(0).hash == std::numeric_limits<std::uint64_t>::max());
  CHECK(entries->at(0).item == full_item());
  CHECK(entries->at(1).mtime == 7);
  CHECK(entries->at(1).size == 60);
  CHECK(entries->at(1).hash == 88);
  CHECK(entries->at(1).item == Item{.id = b(), .title = "A note"});

  const std::optional<Entries> none = parse_index(header);
  REQUIRE(none);
  CHECK(none->empty());
}

TEST_CASE("the index keeps the largest and smallest numbers") {
  using Mtime = std::numeric_limits<std::int64_t>;
  using Size = std::numeric_limits<std::uint64_t>;
  const std::optional<Entries> entries = parse_index(write_index(
      Entries{{.mtime = Mtime::min(), .size = Size::max(), .item = {.id = a()}},
              {.mtime = Mtime::max(), .size = 0, .item = {.id = b()}}}));
  REQUIRE(entries);
  CHECK(entries->at(0).mtime == Mtime::min());
  CHECK(entries->at(0).size == Size::max());
  CHECK(entries->at(1).mtime == Mtime::max());
}

TEST_CASE("the index keeps every status, kind and priority") {
  for (const Status status :
       {Status::none, Status::todo, Status::done, Status::dropped}) {
    CHECK(read_back({.id = a(), .status = status}).status == status);
  }
  for (const Kind kind : {Kind::todo, Kind::note}) {
    CHECK(read_back({.id = a(), .kind = kind}).kind == kind);
  }
  for (const int priority : {1, 2, 3}) {
    CHECK(read_back({.id = a(), .priority = priority}).priority == priority);
  }
}

TEST_CASE("the index keeps text with its own separators in it") {
  const std::string odd = "a\tb\\tc\nd\\\\e\rf \u00e9\\";
  const Item item{
      .id = a(),
      .title = odd,
      .author = odd,
      .summary = odd,
      .projects = {odd, "x"},
      .files = {{.path = "src\\new\\table.cpp"},
                {.kind = FilePath::Kind::project, .project = odd, .path = odd},
                {.kind = FilePath::Kind::home, .path = ""}}};
  CHECK(read_back(item) == item);
}

TEST_CASE("write_index leaves out what an entry doesn't have") {
  Item item = full_item();
  item.tags = {"tag"};
  item.other_properties = {{.name = "EFFORT", .value = "1h"}};
  item.logbook = "- a log entry\n";
  item.description = "Some text\n";
  item.comments = {{.time = item.created.value(), .body = "Hello\n"}};
  CHECK(read_back(item) == full_item());
}

TEST_CASE("parse_index rejects another version") {
  CHECK_FALSE(parse_index(""));
  CHECK_FALSE(
      parse_index(replaced(index_with({small_line}), "index 3", "index 2")));
  CHECK_FALSE(
      parse_index(replaced(index_with({small_line}), "index 3", "index 30")));
  CHECK_FALSE(parse_index(small_line));
}

TEST_CASE("parse_index rejects an index that was cut off") {
  // At the end of a line it can't tell. That's fine: the files without an
  // entry count as new.
  const std::string text = index_with({full_line});
  for (std::size_t size = 0; size < text.size(); ++size) {
    CAPTURE(size);
    CHECK(parse_index(text.substr(0, size)).has_value() ==
          (size == header.size()));
  }
}

TEST_CASE("parse_index rejects damaged lines") {
  struct Change {
    std::string_view from;
    std::string_view to;
  };
  for (const Change& change : std::vector<Change>{
           {.from = "A4K7QZ2M", .to = "A4K"},
           {.from = "-5", .to = ""},
           {.from = "-5", .to = "5x"},
           {.from = "321", .to = "-1"},
           {.from = "321", .to = "99999999999999999999"},
           {.from = "18446744073709551615", .to = ""},
           {.from = "18446744073709551615", .to = "18446744073709551616"},
           {.from = "todo", .to = "TODO"},
           {.from = "todo\ttodo", .to = "todo\t"},
           {.from = "\t1\t", .to = "\t0\t"},
           {.from = "\t1\t", .to = "\t4\t"},
           {.from = "12-20 Sun", .to = "13-20 Sun"},
           {.from = "B7QM2D9X", .to = "B7Q"},
           {.from = "\"my notes\"", .to = "\"my notes"},
           {.from = "infra:src", .to = "/src"},
           {.from = "the parser", .to = "the \\parser"},
           {.from = "the parser", .to = "the parser\\"},
           {.from = "\tIt drops the last line", .to = ""},
           {.from = "last line", .to = "last\tline"},
           {.from = "last line\n", .to = "last line\n\n"},
       }) {
    CAPTURE(change.from);
    CAPTURE(change.to);
    CHECK_FALSE(parse_index(index_with(
        {replaced(std::string(full_line), change.from, change.to)})));
  }
}

TEST_CASE("parse_index rejects entries out of order") {
  CHECK_FALSE(parse_index(index_with({small_line, full_line})));
  CHECK_FALSE(parse_index(index_with({small_line, small_line})));
}

TEST_CASE("load_index reads what save_index saved") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  std::filesystem::create_directory(store.cache);
  SUBCASE("no old index") {}
  SUBCASE("an old index") { write_file(store.index, index_with({small_line})); }
  save_index(store, Entries{{.mtime = -5, .size = 321, .item = full_item()}});

  const Entries entries = load_index(store);
  REQUIRE(entries.size() == 1);
  CHECK(entries[0].mtime == -5);
  CHECK(entries[0].size == 321);
  CHECK(entries[0].item == full_item());
}

TEST_CASE("load_index finds nothing in a missing or damaged index") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  std::filesystem::create_directory(store.cache);
  SUBCASE("missing") {}
  SUBCASE("damaged") {
    write_file(store.index, index_with({small_line, "damaged\n"}));
  }
  CHECK(load_index(store).empty());
}

TEST_CASE("load_index finds nothing in an index that can't be read") {
  const TempDir dir;
  const StoreLayout store(dir.path());
  // A directory in its place: reading it fails on every system.
  std::filesystem::create_directories(store.index);
  CHECK(load_index(store).empty());
}

TEST_CASE("save_index does nothing if it can't write") {
  const TempDir dir;
  const StoreLayout store(dir.path()); // without its .cache directory
  CHECK_NOTHROW(save_index(store, {}));
  CHECK_FALSE(std::filesystem::exists(store.index));
}
