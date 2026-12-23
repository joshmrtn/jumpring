#pragma once

#include "core/id.hpp"
#include "core/item.hpp"

#include <span>
#include <unordered_map>
#include <vector>

namespace jumpring {

// Which items need which, in both directions. An item file only stores what
// its own item needs.
class Graph {
public:
  // `items` holds at most one item per ID. They can need IDs that aren't in
  // it, and can already contain cycles: a merge or a hand edit can do that.
  explicit Graph(std::span<const Item> items);

  // The items that need `id`, sorted, whatever their status. Points into this
  // graph: don't keep it longer than the graph.
  std::span<const Id> blocks(const Id& id) const;

  // What `id` needs, whatever its status, in the order of :NEEDS:, without
  // repeats. Points into this graph too.
  std::span<const Id> needs(const Id& id) const;

  // What `id` needs that isn't done or dropped, in the order of :NEEDS:. If
  // it's empty, `id` isn't blocked. Includes IDs without an item, because
  // their status is unknown. Only looks at what `id` itself needs, not at what
  // those items need in turn. `id` can be done itself.
  std::vector<Id> blocked_by(const Id& id) const;

  // The cycle there would be if `item` needed `needed`: a shortest one, from
  // `item` through `needed` back to `item`, which is in it twice. Empty if
  // there would be none.
  std::vector<Id> would_cycle(const Id& item, const Id& needed) const;

  // The cycles that are already there, as groups of items that all need each
  // other, directly or through others. Cycles that share an item are in one
  // group. Two items that need each other are a cycle; one that needs itself
  // isn't. Sorted, and so is each group.
  std::vector<std::vector<Id>> cycles() const;

private:
  struct Node {
    bool resolved = false; // done or dropped; false without an item
    std::vector<Id> needs = {};
    std::vector<Id> blocks = {};
  };

  std::unordered_map<Id, Node> nodes_;
};

} // namespace jumpring
