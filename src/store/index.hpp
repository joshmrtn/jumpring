#pragma once

#include "core/item.hpp"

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

} // namespace jumpring
