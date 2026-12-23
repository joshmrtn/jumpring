#include "core/graph.hpp"

#include <algorithm>
#include <cstddef>
#include <unordered_set>
#include <utility>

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

std::span<const Id> Graph::needs(const Id& id) const {
  const auto found = nodes_.find(id);
  if (found == nodes_.end()) {
    return {};
  }
  return found->second.needs;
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

// Kosaraju's algorithm for strongly connected components. Not recursive: a long
// chain would overflow the stack.
std::vector<std::vector<Id>> Graph::cycles() const {
  // Depth first along `needs`. An ID is finished after everything it leads to,
  // except what leads back to it.
  struct Visit {
    Id id;
    std::size_t next = 0; // the index of the need to follow next
  };
  std::vector<Id> finished;
  std::unordered_set<Id> seen;
  for (const auto& entry : nodes_) {
    if (!seen.insert(entry.first).second) {
      continue;
    }
    std::vector<Visit> path = {{.id = entry.first}};
    while (!path.empty()) {
      Visit& visit = path.back();
      const std::span<const Id> next_ids = needs(visit.id);
      if (visit.next == next_ids.size()) {
        finished.push_back(visit.id);
        path.pop_back();
        continue;
      }
      const Id& need = next_ids[visit.next++];
      if (seen.insert(need).second) {
        path.push_back({.id = need});
      }
    }
  }

  // From the last finished to the first, collect what leads to each ID. What
  // leads to it but not back finished later, so it's already in another group:
  // the rest is on a cycle with it.
  std::ranges::reverse(finished);
  std::unordered_set<Id> ungrouped = std::move(seen);
  std::vector<std::vector<Id>> groups;
  for (const Id& last : finished) {
    if (ungrouped.erase(last) == 0) {
      continue;
    }
    std::vector<Id> group = {last};
    for (std::size_t i = 0; i < group.size(); ++i) {
      for (const Id& dependent : blocks(group[i])) {
        if (ungrouped.erase(dependent) > 0) {
          group.push_back(dependent);
        }
      }
    }
    if (group.size() > 1) {
      std::ranges::sort(group);
      groups.push_back(std::move(group));
    }
  }
  std::ranges::sort(groups);
  return groups;
}

} // namespace jumpring
