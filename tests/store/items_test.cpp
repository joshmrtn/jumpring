#include "store/items.hpp"

#include "../temp_dir.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;
using jumpring::Finding;
using jumpring::Id;
using jumpring::load_items;
using jumpring::LoadedItems;
using jumpring::write_file;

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
