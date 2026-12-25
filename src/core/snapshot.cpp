#include "core/snapshot.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace jumpring {

Snapshot::Snapshot(std::vector<Item> items, std::vector<Id> unreadable)
    : items_(std::move(items)), unreadable_(std::move(unreadable)) {
  std::ranges::sort(items_, {}, &Item::id);
  std::ranges::sort(unreadable_);
}

const Item* Snapshot::find(const Id& id) const {
  const auto found = std::ranges::lower_bound(items_, id, {}, &Item::id);
  return found != items_.end() && found->id == id ? &*found : nullptr;
}

bool Snapshot::is_unreadable(const Id& id) const {
  return std::ranges::binary_search(unreadable_, id);
}

Snapshot Snapshot::with(Item item) const {
  std::vector<Item> items = items_;
  std::vector<Id> unreadable = unreadable_;
  std::erase_if(items, [&](const Item& old) { return old.id == item.id; });
  std::erase(unreadable, item.id);
  items.push_back(std::move(item));
  return {std::move(items), std::move(unreadable)};
}

PrefixTable Snapshot::prefix_table() const {
  std::vector<Id> ids = unreadable_;
  ids.reserve(ids.size() + items_.size());
  for (const Item& item : items_) {
    ids.push_back(item.id);
  }
  return PrefixTable(std::move(ids));
}

} // namespace jumpring
