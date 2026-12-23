#include "core/graph.hpp"

#include <algorithm>
#include <cstddef>

namespace jumpring {

Graph::Graph(std::span<const Item> items) {
  for (const Item& item : items) {
    // This reference stays valid when nodes_ grows below.
    Node& node = nodes_[item.id];
    node.resolved =
        item.status == Status::done || item.status == Status::dropped;
    for (const Id& need : item.needs) {
      if (std::ranges::find(node.needs, need) == node.needs.end()) {
        node.needs.push_back(need);
        nodes_[need].blocks.push_back(item.id);
      }
    }
  }
  for (auto& [id, node] : nodes_) {
    std::ranges::sort(node.blocks);
  }
}

std::span<const Id> Graph::blocks(const Id& id) const {
  const auto found = nodes_.find(id);
  if (found == nodes_.end()) {
    return {};
  }
  return found->second.blocks;
}

std::vector<Id> Graph::blocked_by(const Id& id) const {
  std::vector<Id> open;
  if (const auto found = nodes_.find(id); found != nodes_.end()) {
    for (const Id& need : found->second.needs) {
      if (!nodes_.at(need).resolved) {
        open.push_back(need);
      }
    }
  }
  return open;
}

std::vector<Id> Graph::would_cycle(const Id& item, const Id& needed) const {
  // Breadth first, so the first way found is a shortest one. Searches
  // backwards, from `item` to what needs it, so that `next` leads forwards:
  // for each ID reached, what it needs on the way to `item`.
  std::unordered_map<Id, Id> next = {{item, item}};
  std::vector<Id> queue = {item};
  for (std::size_t i = 0; i < queue.size() && !next.contains(needed); ++i) {
    const Id current = queue[i]; // a copy: push_back() moves the elements
    for (const Id& dependent : blocks(current)) {
      if (next.try_emplace(dependent, current).second) {
        queue.push_back(dependent);
      }
    }
  }
  if (!next.contains(needed)) {
    return {};
  }

  std::vector<Id> cycle = {item};
  for (Id at = needed; at != item; at = next.at(at)) {
    cycle.push_back(at);
  }
  cycle.push_back(item);
  return cycle;
}

} // namespace jumpring
