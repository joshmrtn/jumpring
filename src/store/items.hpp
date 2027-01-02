#pragma once

#include "core/finding.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/org.hpp"
#include "core/snapshot.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace jumpring {

struct LoadedItems {
  Snapshot snapshot;
  // What's wrong with the files, in order of their names. validate() has the
  // rest: what's wrong with the items.
  std::vector<Finding> findings = {};
  // What layout_notes() says about the files, in the same order. Only from
  // load_items(): the others have no use for it.
  std::vector<Finding> notes = {};
  // content_hash() of each item's file. Not for unreadable files.
  std::unordered_map<Id, std::uint64_t> hashes = {};
};

// Reads every item file in `dir`. One bad file never stops the others from
// loading: it's reported, and its ID is marked unreadable in the snapshot.
//
// Files that don't end in ".org", or start with a dot, are ignored: editors
// put their own files next to the one being edited. Any other name than an ID
// in upper case is reported.
//
// Needs no lock: a file is replaced as a whole, and one that's deleted during
// this is left out. Throws std::system_error if `dir` can't be listed.
LoadedItems load_items(const std::filesystem::path& dir);

// Like load_items(), but the items only have what the index keeps: see
// IndexEntry. Don't pass one to save_item(), which needs the whole item.
//
// Much faster, since it only opens the files that changed since the last time,
// going by their time and size, and the ones with findings. Then it updates the
// index. It also opens files that changed less than 2 seconds before `now`, the
// time right before the call: they aren't in the index yet.
//
// Misses a change if the program that made it put back the file's old time and
// kept the size, and on Windows, maybe one made through another hard link.
LoadedItems load_metadata(const StoreLayout& store,
                          std::chrono::system_clock::time_point now);

// The text of the item's file, unchanged. Throws std::system_error if it can't
// be read.
std::string read_item_text(const StoreLayout& store, const Id& id);

// The whole item, read from its file: what save_item() needs as `old`. Throws
// JrError with ExitCode::failed if the file can't be read as an item, and
// std::system_error if it can't be read at all.
Item read_item(const StoreLayout& store, const Id& id);

// The functions below check the new text before writing it: it must read back
// as `item`, and have no problems the file didn't have before, not even
// warnings. If it doesn't pass, they throw JrError with ExitCode::invalid and
// leave the file as it was. They throw std::system_error if reading or writing
// fails.

// The check that save_new_item() does, without saving. For a command that must
// save something else first.
void check_new_item(const Item& item);

// Creates the item's file, and returns the content_hash() of its text. Throws
// JrError with ExitCode::busy if it exists.
std::uint64_t save_new_item(const StoreLayout& store, const Item& item,
                            const WriteLock& lock);

struct SavedItem {
  // The values that couldn't be read and are now gone, such as
  // "DEADLINE <soon>": tell the user.
  std::vector<std::string> removed = {};
  // What's wrong with the file as it is now.
  std::vector<Finding> findings = {};
  // content_hash() of the file's text before and after.
  std::uint64_t old_hash = 0;
  std::uint64_t hash = 0;
};

// Changes the item's file from `old`, the item as it was loaded, to `item`.
// What can be changed is up to update_item(). Writes nothing if the text stays
// the same.
//
// Throws JrError with ExitCode::busy if the file no longer holds `old`. The
// lock doesn't keep out editors or git, and their changes would be undone.
// So the file is compared once more right before it's replaced, and again after
// every wait for a program that has it open. Only a change in the moment
// between that and the rename is still undone.
SavedItem save_item(const StoreLayout& store, const Item& old, const Item& item,
                    const WriteLock& lock, const Clear& clear = {});

} // namespace jumpring
