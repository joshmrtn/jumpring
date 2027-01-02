#pragma once

#include "core/item.hpp"
#include "store/layout.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

// What the index knows about one item file.
struct IndexEntry {
  // The file's DirEntry when it was read. If either differs now, the file has
  // changed since.
  std::int64_t mtime = 0;
  std::uint64_t size = 0;
  // content_hash() of the file's text. Says whether the text itself changed:
  // git can give a file a new time with the same text in it.
  std::uint64_t hash = 0;
  // Only what lists and checks need. The tags, other properties, logbook,
  // description and comments are always empty here, whatever the file has:
  // read the file before showing or changing the item.
  Item item;
};

// The index as text: a line with the version, then one line per entry.
// `entries` must be sorted by ID, without repeats. Leaves out the parts of an
// item that IndexEntry doesn't have.
std::string write_index(std::span<const IndexEntry> entries);

// Reads what write_index() wrote. Nothing if any of it is damaged or it's from
// another version: the index is only a cache, so it can be built again.
std::optional<std::vector<IndexEntry>> parse_index(std::string_view text);

// The entries in the store's index file. None if it's missing, damaged or can't
// be read: then every item file counts as new, which is slower but not wrong.
std::vector<IndexEntry> load_index(const StoreLayout& store);

// Replaces the store's index file. `entries` as for write_index(). Needs no
// lock: if two processes do this at once, the last one wins, and load_index()
// never sees half a file.
//
// Does nothing if the file can't be written, say because the disk is full. A
// command that did its work shouldn't fail because of a cache.
void save_index(const StoreLayout& store, std::span<const IndexEntry> entries);

} // namespace jumpring
