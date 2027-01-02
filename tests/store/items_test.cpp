#include "store/items.hpp"

#include "../temp_dir.hpp"
#include "core/error.hpp"
#include "core/hash.hpp"
#include "core/item.hpp"
#include "core/org.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/index.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using jumpring::content_hash;
using jumpring::ExitCode;
using jumpring::Finding;
using jumpring::Id;
using jumpring::IndexEntry;
using jumpring::Item;
using jumpring::JrError;
using jumpring::load_index;
using jumpring::load_items;
using jumpring::load_metadata;
using jumpring::LoadedItems;
using jumpring::parse_item;
using jumpring::read_file;
using jumpring::save_index;
using jumpring::save_item;
using jumpring::save_new_item;
using jumpring::SavedItem;
using jumpring::Status;
using jumpring::StoreLayout;
using jumpring::write_file;
using jumpring::WriteLock;

namespace {

using Keys = std::vector<std::string>;

Id a() { return Id::parse("A4K7QZ2M").value(); }
Id b() { return Id::parse("B7QM2D9X").value(); }

std::string todo(const std::string& id, const std::string& title) {
  return "* TODO " + title + "\n:PROPERTIES:\n:JR_ID: " + id + "\n:END:\n";
}

Keys keys(const LoadedItems& loaded) {
  Keys result;
  result.reserve(loaded.findings.size());
  for (const Finding& finding : loaded.findings) {
    result.push_back(finding.key);
  }
  return result;
}

// An hour from now. By then, the files that a test writes are old enough for
// the index.
std::chrono::system_clock::time_point later() {
  return std::chrono::system_clock::now() + std::chrono::hours(1);
}

// Gives the item in the index another title than its file has. If loading then
// returns this title, it didn't open the file.
void mark_index(const StoreLayout& store) {
  std::vector<IndexEntry> entries = load_index(store);
  REQUIRE(entries.size() == 1);
  entries[0].item.title = "From the index";
  save_index(store, entries);
}

// The title of item a(), or nothing if it isn't there.
std::optional<std::string> title(const LoadedItems& loaded) {
  const Item* item = loaded.snapshot.find(a());
  return item != nullptr ? std::optional(item->title) : std::nullopt;
}

// A store with the lock held, and the file of item a().
struct TestStore {
  // Writes the file and returns the item in it.
  [[nodiscard]] Item put(const std::string& text) const {
    write_file(file, text);
    return parse_item(text, a()).item.value();
  }

  // What saving failed with, if it did.
  [[nodiscard]] std::optional<ExitCode> save(const Item& old,
                                             const Item& item) const {
    try {
      save_item(layout, old, item, lock);
    } catch (const JrError& error) {
      return error.code();
    }
    return std::nullopt;
  }

  [[nodiscard]] std::optional<ExitCode> save_new(const Item& item) const {
    try {
      save_new_item(layout, item, lock);
    } catch (const JrError& error) {
      return error.code();
    }
    return std::nullopt;
  }

  TempDir dir;
  StoreLayout layout{dir.path()};
  fs::path file = layout.items / "A4K7QZ2M.org";
  WriteLock lock{lock_file(layout)};

private:
  // The lock can only be taken once the store exists.
  static fs::path lock_file(const StoreLayout& layout) {
    create_store(layout);
    return layout.lock;
  }
};

} // namespace

TEST_CASE("load_items reads every item") {
  const TempDir dir;
  CHECK(load_items(dir.path()).snapshot.items().empty());

  write_file(dir.path() / "B7QM2D9X.org", todo("B7QM2D9X", "Second"));
  write_file(dir.path() / "A4K7QZ2M.org", todo("A4K7QZ2M", "First"));
  const LoadedItems loaded = load_items(dir.path());

  REQUIRE(loaded.snapshot.items().size() == 2);
  CHECK(loaded.snapshot.items()[0].title == "First");
  CHECK(loaded.snapshot.items()[1].title == "Second");
  CHECK(loaded.findings.empty());
}

TEST_CASE("load_items reports a bad file and still loads the others") {
  const TempDir dir;
  write_file(dir.path() / "A4K7QZ2M.org", "not an item\n");
  write_file(dir.path() / "B7QM2D9X.org", todo("B7QM2D9X", "Fine"));
  const LoadedItems loaded = load_items(dir.path());

  CHECK(loaded.snapshot.is_unreadable(a()));
  CHECK(loaded.snapshot.find(b()) != nullptr);
  CHECK(keys(loaded) == Keys{"no-heading A4K7QZ2M"});
}

TEST_CASE("load_items keeps an item that has findings") {
  const TempDir dir;
  write_file(dir.path() / "A4K7QZ2M.org", todo("A4K7QZ2M", "One") + "* Two\n");
  const LoadedItems loaded = load_items(dir.path());

  CHECK(loaded.snapshot.find(a()) != nullptr);
  CHECK_FALSE(loaded.snapshot.is_unreadable(a()));
  CHECK(loaded.findings.size() == 1);
}

TEST_CASE("load_items ignores files that aren't items") {
  const TempDir dir;
  fs::create_directory(dir.path() / "directory.org");
  // From Emacs: a backup, an auto-save and a lock.
  for (const char* name :
       {"A4K7QZ2M.org~", "#A4K7QZ2M.org#", ".#A4K7QZ2M.org", "notes.txt"}) {
    write_file(dir.path() / name, todo("A4K7QZ2M", "Not this one"));
  }
  const LoadedItems loaded = load_items(dir.path());

  CHECK(loaded.snapshot.items().empty());
  CHECK_FALSE(loaded.snapshot.is_unreadable(a()));
  CHECK(loaded.findings.empty());
}

TEST_CASE("load_items reports names that aren't an ID in upper case") {
  const TempDir dir;
  write_file(dir.path() / "A4K7QZ2M (copy).org", todo("A4K7QZ2M", "Copy"));
  write_file(dir.path() / "b7qm2d9x.org", todo("B7QM2D9X", "Lower case"));
  const LoadedItems loaded = load_items(dir.path());

  CHECK(loaded.snapshot.items().empty());
  // Its ID is clear, so items that need it don't get "doesn't exist" too.
  CHECK(loaded.snapshot.is_unreadable(b()));
  CHECK(keys(loaded) == Keys{"bad-file-name A4K7QZ2M (copy).org",
                             "bad-file-name b7qm2d9x.org"});
}

// Enough files for several threads.
TEST_CASE("load_items keeps many files in order of their names") {
  const TempDir dir;
  Keys titles;
  Keys expected;
  for (int i = 10; i < 90; ++i) {
    const std::string id = "A4K7QZ" + std::to_string(i);
    const bool bad = i % 3 == 0;
    write_file(dir.path() / (id + ".org"),
               bad ? "not an item\n" : todo(id, id));
    (bad ? expected : titles).push_back(bad ? "no-heading " + id : id);
  }
  const LoadedItems loaded = load_items(dir.path());

  Keys loaded_titles;
  for (const Item& item : loaded.snapshot.items()) {
    loaded_titles.push_back(item.title);
  }
  CHECK(loaded_titles == titles);
  CHECK(keys(loaded) == expected);
}

TEST_CASE("load_items throws if the directory is missing") {
  const TempDir dir;
  CHECK_THROWS_AS(load_items(dir.path() / "missing"), std::system_error);
}

#ifdef _WIN32
// Only here: on Linux, root can read any file, and CI runs the tests as root.
TEST_CASE("load_items reports a file the system won't let it read") {
  const TempDir dir;
  write_file(dir.path() / "A4K7QZ2M.org", todo("A4K7QZ2M", "Locked"));
  write_file(dir.path() / "B7QM2D9X.org", todo("B7QM2D9X", "Fine"));
  // Windows doesn't let others read what's locked.
  const jumpring::FileLockPtr lock =
      jumpring::try_lock_file(dir.path() / "A4K7QZ2M.org");
  REQUIRE(lock);
  const LoadedItems loaded = load_items(dir.path());

  CHECK(loaded.snapshot.is_unreadable(a()));
  CHECK(loaded.snapshot.find(b()) != nullptr);
  CHECK(keys(loaded) == Keys{"cant-read-file A4K7QZ2M"});
}
#endif

TEST_CASE("load_metadata gives the same with and without an index") {
  const TestStore store;
  // One of everything: tags, another property, a log entry, a description and
  // a comment, which the index doesn't keep.
  const std::string text =
      "* TODO [#A] Title :tag:\n:PROPERTIES:\n:JR_ID: A4K7QZ2M\n"
      ":EFFORT: 1h\n:END:\n:LOGBOOK:\n- a log entry\n:END:\nSome text\n"
      "** Comments\n*** [2026-12-20 Sun 09:12]\nOne\n";
  const Item whole = store.put(text);
  REQUIRE_FALSE(whole.tags.empty());
  REQUIRE_FALSE(whole.other_properties.empty());
  REQUIRE_FALSE(whole.logbook.empty());
  REQUIRE_FALSE(whole.description.empty());
  REQUIRE_FALSE(whole.comments.empty());
  // Has a finding, so it never gets into the index.
  std::string other = text + "* A second heading\n";
  other.replace(other.find("A4K7QZ2M"), Id::length, "B7QM2D9X");
  write_file(store.layout.items / "B7QM2D9X.org", other);
  write_file(store.layout.items / "C0000000.org", "not an item\n");

  const LoadedItems first = load_metadata(store.layout, later());
  const LoadedItems second = load_metadata(store.layout, later());
  for (const LoadedItems* loaded : {&first, &second}) {
    CHECK(loaded->snapshot.items().size() == 2);
    for (const Item& item : loaded->snapshot.items()) {
      CHECK(item == Item{.id = item.id,
                         .title = "Title",
                         .status = Status::todo,
                         .kind = whole.kind,
                         .priority = 1});
    }
    CHECK(loaded->snapshot.is_unreadable(Id::parse("C0000000").value()));
    CHECK(keys(*loaded) == keys(load_items(store.layout.items)));
  }
  CHECK(load_index(store.layout).size() == 1);
}

TEST_CASE("loading items gives the hash of each file's text") {
  const TestStore store;
  const std::string text = todo("A4K7QZ2M", "Title");
  write_file(store.file, text);
  // Has a finding, so it never gets into the index.
  const std::string damaged = todo("B7QM2D9X", "Other") + "* Second heading\n";
  write_file(store.layout.items / "B7QM2D9X.org", damaged);
  write_file(store.layout.items / "C0000000.org", "not an item\n");

  const std::unordered_map<Id, std::uint64_t> expected = {
      {a(), content_hash(text)}, {b(), content_hash(damaged)}};
  CHECK(load_items(store.layout.items).hashes == expected);
  CHECK(load_metadata(store.layout, later()).hashes == expected);
  REQUIRE(load_index(store.layout).size() == 1);
  CHECK(load_metadata(store.layout, later()).hashes == expected);
}

TEST_CASE("an item's hash changes with its text, not with its file's time") {
  const TestStore store;
  const std::string text = todo("A4K7QZ2M", "Title");
  write_file(store.file, text);
  const auto hash = [&] {
    return load_metadata(store.layout, later()).hashes.at(a());
  };
  const std::uint64_t old = hash();

  // As when git switches to another branch and back.
  fs::last_write_time(store.file,
                      fs::last_write_time(store.file) - std::chrono::hours(1));
  CHECK(hash() == old);

  // The index doesn't keep comments, but they count as well.
  write_file(store.file,
             text + "** Comments\n*** [2026-12-20 Sun 09:12]\nHi\n");
  CHECK(hash() != old);
}

TEST_CASE("load_metadata only opens a file that changed") {
  const TestStore store;
  write_file(store.file, todo("A4K7QZ2M", "Old"));
  // Setting a time can round it. So set it here too, and the one set below is
  // exactly the same.
  const fs::file_time_type time = fs::last_write_time(store.file);
  fs::last_write_time(store.file, time);
  load_metadata(store.layout, later());
  mark_index(store.layout);

  std::string expected = "New";
  SUBCASE("unchanged") { expected = "From the index"; }
  SUBCASE("another time, but the same size") {
    write_file(store.file, todo("A4K7QZ2M", "New"));
    // An older one, as when a backup is put back.
    fs::last_write_time(store.file, time - std::chrono::hours(1));
  }
  SUBCASE("another size, but the same time") {
    write_file(store.file, todo("A4K7QZ2M", "Longer"));
    fs::last_write_time(store.file, time);
    expected = "Longer";
  }
  CHECK(title(load_metadata(store.layout, later())) == expected);
  // The new index has it too.
  CHECK(load_index(store.layout).at(0).item.title == expected);
}

TEST_CASE("load_metadata sees a change right after it read the file") {
  const TestStore store;
  const auto now = std::chrono::system_clock::now();
  write_file(store.file, todo("A4K7QZ2M", "Old"));
  // Set here too, since that can round it: see above.
  const fs::file_time_type time = fs::last_write_time(store.file);
  fs::last_write_time(store.file, time);
  CHECK(title(load_metadata(store.layout, now)) == "Old");

  // The same size and time, as when the system's clock hasn't moved on yet.
  write_file(store.file, todo("A4K7QZ2M", "New"));
  fs::last_write_time(store.file, time);
  CHECK(title(load_metadata(store.layout, now)) == "New");
  CHECK(load_index(store.layout).empty());

  // Once the file is older, it's in the index.
  CHECK(title(load_metadata(store.layout, later())) == "New");
  CHECK(load_index(store.layout).size() == 1);
}

TEST_CASE("load_metadata notices new and deleted files") {
  const TestStore store;
  const fs::path other = store.layout.items / "B7QM2D9X.org";
  write_file(other, todo("B7QM2D9X", "Second"));
  load_metadata(store.layout, later());
  // Before the other one in the index, which must stay sorted.
  write_file(store.file, todo("A4K7QZ2M", "First"));
  CHECK(load_metadata(store.layout, later()).snapshot.items().size() == 2);
  CHECK(load_index(store.layout).size() == 2);

  fs::remove(other);
  CHECK(load_metadata(store.layout, later()).snapshot.items().size() == 1);
  CHECK(load_index(store.layout).size() == 1);
}

TEST_CASE("load_metadata drops a file from the index once it has findings") {
  const TestStore store;
  write_file(store.file, todo("A4K7QZ2M", "Title"));
  load_metadata(store.layout, later());
  write_file(store.file, "not an item\n");
  CHECK(load_metadata(store.layout, later()).snapshot.is_unreadable(a()));
  CHECK(load_index(store.layout).empty());
}

TEST_CASE("load_metadata still reports a file renamed to lower case") {
  const TestStore store;
  write_file(store.file, todo("A4K7QZ2M", "Title"));
  load_metadata(store.layout, later());
  // Keeps its time and size.
  fs::rename(store.file, store.layout.items / "a4k7qz2m.org");
  const LoadedItems loaded = load_metadata(store.layout, later());
  CHECK(loaded.snapshot.is_unreadable(a()));
  CHECK(keys(loaded) == Keys{"bad-file-name a4k7qz2m.org"});
}

TEST_CASE("load_metadata only writes the index if it changed") {
  const TestStore store;
  write_file(store.file, todo("A4K7QZ2M", "Title"));
  // Opened every time, but that doesn't change the index.
  write_file(store.layout.items / "B7QM2D9X.org", "not an item\n");
  load_metadata(store.layout, later());
  REQUIRE(fs::exists(store.layout.index));
  const fs::file_time_type old =
      fs::last_write_time(store.layout.index) - std::chrono::hours(1);
  fs::last_write_time(store.layout.index, old);
  load_metadata(store.layout, later());
  CHECK(fs::last_write_time(store.layout.index) == old);
}

TEST_CASE("save_new_item creates the item's file") {
  const TestStore store;
  // Without a newline at the end, which the file gets.
  const Item item{.id = a(), .title = "First", .description = "Some text"};
  CHECK(store.save_new(item) == std::nullopt);

  const LoadedItems loaded = load_items(store.layout.items);
  REQUIRE(loaded.snapshot.find(a()) != nullptr);
  CHECK(loaded.snapshot.find(a())->title == "First");
  CHECK(loaded.snapshot.find(a())->description == "Some text\n");
  CHECK(loaded.findings.empty());
}

TEST_CASE("save_new_item never replaces a file") {
  const TestStore store;
  write_file(store.file, "anything");
  CHECK(store.save_new({.id = a(), .title = "First"}) == ExitCode::busy);
  CHECK(read_file(store.file) == "anything");
}

TEST_CASE("save_new_item refuses an item that would read back differently") {
  const TestStore store;
  // The first word would become the keyword.
  CHECK(store.save_new({.id = a(), .title = "TODO conventions"}) ==
        ExitCode::invalid);
  CHECK_FALSE(fs::exists(store.file));
}

TEST_CASE("save_item changes only what differs") {
  const TestStore store;
  const Item old = store.put(todo("A4K7QZ2M", "Old") + "Some   text\n");
  Item item = old;
  item.title = "New";
  CHECK(store.save(old, item) == std::nullopt);
  CHECK(read_file(store.file) == todo("A4K7QZ2M", "New") + "Some   text\n");
}

TEST_CASE("save_item writes nothing if nothing changed") {
  const TestStore store;
  const Item old = store.put(todo("A4K7QZ2M", "Same"));
  // Makes any write fail.
  const StoreLayout no_cache = [&] {
    StoreLayout layout = store.layout;
    layout.cache = store.dir.path() / "missing";
    return layout;
  }();
  CHECK_NOTHROW(save_item(no_cache, old, old, store.lock));
}

TEST_CASE("save_item returns what it removed and what's still wrong") {
  const TestStore store;
  const Item old = store.put("* TODO [#D] Title\nDEADLINE: <soon>\n"
                             ":PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n");
  const SavedItem saved =
      save_item(store.layout, old, old, store.lock, {.deadline = true});
  CHECK(saved.removed == std::vector<std::string>{"DEADLINE <soon>"});
  REQUIRE(saved.findings.size() == 1);
  CHECK(saved.findings[0].key == "bad-value A4K7QZ2M priority [#D]");
}

TEST_CASE("save_item doesn't undo a change made after loading") {
  const TestStore store;
  const Item old = store.put(todo("A4K7QZ2M", "Old"));
  Item item = old;
  item.status = Status::done;

  SUBCASE("edited") {
    const std::string edited = todo("A4K7QZ2M", "Edited by hand");
    write_file(store.file, edited);
    CHECK(store.save(old, item) == ExitCode::busy);
    CHECK(read_file(store.file) == edited);
  }
  SUBCASE("can't be read as an item any more") {
    write_file(store.file, "not an item\n");
    CHECK(store.save(old, item) == ExitCode::busy);
    CHECK(read_file(store.file) == "not an item\n");
  }
  SUBCASE("deleted") {
    fs::remove(store.file);
    CHECK(store.save(old, item) == ExitCode::busy);
    CHECK_FALSE(fs::exists(store.file));
  }
}

#ifdef _WIN32 // elsewhere, an open file doesn't hold up the rename
TEST_CASE("save_item doesn't undo a change made while it waits") {
  const TestStore store;
  const Item old = store.put(todo("A4K7QZ2M", "Old"));
  Item item = old;
  item.status = Status::done;
  const std::string edited = todo("A4K7QZ2M", "Edited by hand");

  // std::ifstream doesn't share delete, so the rename has to wait.
  std::ifstream blocker(store.file);
  REQUIRE(blocker.is_open());
  const std::jthread editor([&] { // joined at the end of the test
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    write_file(store.file, edited);
    // Stay in the way for a few more attempts. Otherwise the rename could
    // succeed right after a check that came just before the edit.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    blocker.close();
  });
  CHECK(store.save(old, item) == ExitCode::busy);
  CHECK(read_file(store.file) == edited);
}
#endif

TEST_CASE("save_item refuses text that would damage the file") {
  const TestStore store;
  const std::string text = todo("A4K7QZ2M", "Title") +
                           "** Comments\n*** [2026-12-20 Sun 09:12]\nOne\n";
  const Item old = store.put(text);
  Item item = old;

  SUBCASE("reads back differently") { item.title = "Title :tag:"; }
  SUBCASE("reads back the same, but with a new finding") {
    item.description = "* one\n";
  }
  SUBCASE("update_item refuses it") { item.comments.clear(); }
  CHECK(store.save(old, item) == ExitCode::invalid);
  CHECK(read_file(store.file) == text);
}

TEST_CASE("save_item refuses a change that update_item can't write") {
  const TestStore store;
  const std::string text = todo("A4K7QZ2M", "Title");
  const Item old = store.put(text);
  Item item = old;
  item.tags = {"urgent"};
  CHECK(store.save(old, item) == ExitCode::invalid);
  CHECK(read_file(store.file) == text);
}

TEST_CASE("save_item accepts the file's own line endings and indentation") {
  const TestStore store;
  const std::string head = "* TODO Title\r\n"
                           "  :PROPERTIES:\r\n"
                           "  :JR_ID: A4K7QZ2M\r\n"
                           "  :END:\r\n";
  const std::string old_entry = "  - Note taken on [2026-12-20 Sun 09:12]\r\n";
  const Item old =
      store.put(head + "  :LOGBOOK:\r\n" + old_entry + "  :END:\r\n");
  Item item = old;
  item.logbook = "- Note taken on [2026-12-21 Mon 09:12]\n" + old.logbook;
  item.description = "One\nTwo";
  CHECK(store.save(old, item) == std::nullopt);
  CHECK(read_file(store.file) ==
        head + "  :LOGBOOK:\r\n  - Note taken on [2026-12-21 Mon 09:12]\r\n" +
            old_entry + "  :END:\r\nOne\r\nTwo\r\n");
}

TEST_CASE("save_item can change a file that has findings") {
  const TestStore store;
  // Two planning lines, from a union merge. The finding's key contains the
  // second line, so changing that line gives the finding another key.
  const Item old = store.put("* DONE Title\n"
                             "SCHEDULED: <2026-12-20 Sun>\n"
                             "DEADLINE: <2026-12-24 Thu> "
                             "CLOSED: [2026-12-21 Mon 09:12]\n"
                             ":PROPERTIES:\n:JR_ID: A4K7QZ2M\n:END:\n");
  REQUIRE(old.closed);
  Item item = old;
  item.status = Status::todo;
  item.closed.reset();
  CHECK(store.save(old, item) == std::nullopt);
  CHECK(parse_item(read_file(store.file), a()).item == item);
}
