#pragma once

#include "core/id.hpp"
#include "core/item.hpp"
#include "core/prefix_table.hpp"

#include <span>
#include <vector>

namespace jumpring {

// Everything in the store at one moment.
class Snapshot {
public:
  // `items` holds at most one item per ID. `unreadable` has the IDs, from the
  // file names, of the files that parse_item() got no item from.
  Snapshot(std::vector<Item> items, std::vector<Id> unreadable);

  // Sorted by ID.
  [[nodiscard]] std::span<const Item> items() const { return items_; }

  // Null if there is no such item, or its file is unreadable. Points into this
  // snapshot: don't keep it longer than the snapshot.
  [[nodiscard]] const Item* find(const Id& id) const;

  // Whether `id` has a file, but one that can't be read as an item.
  [[nodiscard]] bool is_unreadable(const Id& id) const;

  // A copy with `item` added, or put in place of the item or unreadable file
  // that has its ID: what the store would be after saving it.
  [[nodiscard]] Snapshot with(Item item) const;

  // Every ID in use, those of unreadable files included. Makes a new table on
  // every call: keep it if you need it more than once.
  [[nodiscard]] PrefixTable prefix_table() const;

private:
  std::vector<Item> items_;
  std::vector<Id> unreadable_; // sorted
};

} // namespace jumpring
