#include "store/items.hpp"

#include "../temp_dir.hpp"
#include "core/error.hpp"
#include "core/item.hpp"
#include "core/org.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using jumpring::ExitCode;
using jumpring::Finding;
using jumpring::Id;
using jumpring::Item;
using jumpring::JrError;
using jumpring::load_items;
using jumpring::LoadedItems;
using jumpring::parse_item;
using jumpring::read_file;
using jumpring::save_item;
using jumpring::save_new_item;
using jumpring::Status;
using jumpring::StoreLayout;
using jumpring::write_file;
using jumpring::WriteLock;

namespace {

using Keys = std::vector<std::string>;

Id a() { return Id::parse("A48K7QZ2").value(); }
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
  fs::path file = layout.items / "A48K7QZ2.org";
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
  write_file(dir.path() / "A48K7QZ2.org", todo("A48K7QZ2", "First"));
  const LoadedItems loaded = load_items(dir.path());

  REQUIRE(loaded.snapshot.items().size() == 2);
  CHECK(loaded.snapshot.items()[0].title == "First");
  CHECK(loaded.snapshot.items()[1].title == "Second");
  CHECK(loaded.findings.empty());
}

TEST_CASE("load_items reports a bad file and still loads the others") {
  const TempDir dir;
  write_file(dir.path() / "A48K7QZ2.org", "not an item\n");
  write_file(dir.path() / "B7QM2D9X.org", todo("B7QM2D9X", "Fine"));
  const LoadedItems loaded = load_items(dir.path());

  CHECK(loaded.snapshot.is_unreadable(a()));
  CHECK(loaded.snapshot.find(b()) != nullptr);
  CHECK(keys(loaded) == Keys{"no-heading A48K7QZ2"});
}

TEST_CASE("load_items keeps an item that has findings") {
  const TempDir dir;
  write_file(dir.path() / "A48K7QZ2.org", todo("A48K7QZ2", "One") + "* Two\n");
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
       {"A48K7QZ2.org~", "#A48K7QZ2.org#", ".#A48K7QZ2.org", "notes.txt"}) {
    write_file(dir.path() / name, todo("A48K7QZ2", "Not this one"));
  }
  const LoadedItems loaded = load_items(dir.path());

  CHECK(loaded.snapshot.items().empty());
  CHECK_FALSE(loaded.snapshot.is_unreadable(a()));
  CHECK(loaded.findings.empty());
}

TEST_CASE("load_items reports names that aren't an ID in upper case") {
  const TempDir dir;
  write_file(dir.path() / "A48K7QZ2 (copy).org", todo("A48K7QZ2", "Copy"));
  write_file(dir.path() / "b7qm2d9x.org", todo("B7QM2D9X", "Lower case"));
  const LoadedItems loaded = load_items(dir.path());

  CHECK(loaded.snapshot.items().empty());
  // Its ID is clear, so items that need it don't get "doesn't exist" too.
  CHECK(loaded.snapshot.is_unreadable(b()));
  CHECK(keys(loaded) == Keys{"bad-file-name A48K7QZ2 (copy).org",
                             "bad-file-name b7qm2d9x.org"});
}

// Enough files for several threads.
TEST_CASE("load_items keeps many files in order of their names") {
  const TempDir dir;
  Keys titles;
  Keys expected;
  for (int i = 10; i < 90; ++i) {
    const std::string id = "A48K7Q" + std::to_string(i);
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
  write_file(dir.path() / "A48K7QZ2.org", todo("A48K7QZ2", "Locked"));
  write_file(dir.path() / "B7QM2D9X.org", todo("B7QM2D9X", "Fine"));
  // Windows doesn't let others read what's locked.
  const jumpring::FileLockPtr lock =
      jumpring::try_lock_file(dir.path() / "A48K7QZ2.org");
  REQUIRE(lock);
  const LoadedItems loaded = load_items(dir.path());

  CHECK(loaded.snapshot.is_unreadable(a()));
  CHECK(loaded.snapshot.find(b()) != nullptr);
  CHECK(keys(loaded) == Keys{"cant-read-file A48K7QZ2"});
}
#endif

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
  const Item old = store.put(todo("A48K7QZ2", "Old") + "Some   text\n");
  Item item = old;
  item.title = "New";
  CHECK(store.save(old, item) == std::nullopt);
  CHECK(read_file(store.file) == todo("A48K7QZ2", "New") + "Some   text\n");
}

TEST_CASE("save_item writes nothing if nothing changed") {
  const TestStore store;
  const Item old = store.put(todo("A48K7QZ2", "Same"));
  // Makes any write fail.
  const StoreLayout no_cache = [&] {
    StoreLayout layout = store.layout;
    layout.cache = store.dir.path() / "missing";
    return layout;
  }();
  CHECK_NOTHROW(save_item(no_cache, old, old, store.lock));
}

TEST_CASE("save_item doesn't undo a change made after loading") {
  const TestStore store;
  const Item old = store.put(todo("A48K7QZ2", "Old"));
  Item item = old;
  item.status = Status::done;

  SUBCASE("edited") {
    const std::string edited = todo("A48K7QZ2", "Edited by hand");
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
  const Item old = store.put(todo("A48K7QZ2", "Old"));
  Item item = old;
  item.status = Status::done;
  const std::string edited = todo("A48K7QZ2", "Edited by hand");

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
  const std::string text = todo("A48K7QZ2", "Title") +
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
  const std::string text = todo("A48K7QZ2", "Title");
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
                           "  :JR_ID: A48K7QZ2\r\n"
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
                             ":PROPERTIES:\n:JR_ID: A48K7QZ2\n:END:\n");
  REQUIRE(old.closed);
  Item item = old;
  item.status = Status::todo;
  item.closed.reset();
  CHECK(store.save(old, item) == std::nullopt);
  CHECK(parse_item(read_file(store.file), a()).item == item);
}
