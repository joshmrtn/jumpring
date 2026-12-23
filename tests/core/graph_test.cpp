#include "core/graph.hpp"

#include "doctest/doctest.h"

#include <cstddef>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using jumpring::Graph;
using jumpring::Id;
using jumpring::Item;
using jumpring::Status;

namespace {

// "A" is short for A0000000.
Id id(std::string_view text) {
  std::string full(text);
  full.resize(Id::length, '0');
  return Id::parse(full).value();
}

Item item(std::string_view name, Status status,
          const std::vector<std::string_view>& needs = {}) {
  Item result{.id = id(name), .status = status};
  for (const std::string_view need : needs) {
    result.needs.push_back(id(need));
  }
  return result;
}

Item todo(std::string_view name,
          const std::vector<std::string_view>& needs = {}) {
  return item(name, Status::todo, needs);
}

// The first characters of the IDs, so a failing CHECK prints them.
std::string names(std::span<const Id> ids) {
  std::string joined;
  for (const Id& each : ids) {
    joined += joined.empty() ? "" : " ";
    joined += each.text().front();
  }
  return joined;
}

} // namespace

TEST_CASE("Graph::blocks lists the items that need an item, sorted") {
  const std::vector<Item> items = {todo("C", {"A"}), todo("A"),
                                   item("B", Status::done, {"A"}),
                                   todo("D", {"C"})};
  const Graph graph(items);
  CHECK(names(graph.blocks(id("A"))) == "B C");
  CHECK(names(graph.blocks(id("C"))) == "D");
  CHECK(names(graph.blocks(id("D"))) == "");
}

TEST_CASE("Graph::blocked_by lists what isn't done or dropped") {
  const std::vector<Item> items = {todo("A", {"F", "B", "C", "D"}), todo("B"),
                                   item("C", Status::done),
                                   item("D", Status::dropped), todo("F")};
  const Graph graph(items);
  CHECK(names(graph.blocked_by(id("A"))) == "F B"); // order of :NEEDS:
  CHECK(names(graph.blocked_by(id("B"))) == "");
}

TEST_CASE("Graph::blocked_by only looks at an item's own needs") {
  const std::vector<Item> items = {todo("A", {"B"}),
                                   item("B", Status::done, {"C"}), todo("C")};
  const Graph graph(items);
  CHECK(names(graph.blocked_by(id("A"))) == "");
  CHECK(names(graph.blocked_by(id("B"))) == "C"); // done, C skipped
}

TEST_CASE("Graph: a note never resolves, unless it's dropped") {
  const std::vector<Item> items = {todo("A", {"B", "C"}),
                                   item("B", Status::none),
                                   item("C", Status::dropped)};
  CHECK(names(Graph(items).blocked_by(id("A"))) == "B");
}

TEST_CASE("Graph: an ID without an item blocks what needs it") {
  const std::vector<Item> items = {todo("A", {"X"})};
  const Graph graph(items);
  CHECK(names(graph.blocked_by(id("A"))) == "X");
  CHECK(names(graph.blocks(id("X"))) == "A");
  CHECK(names(graph.blocked_by(id("X"))) == "");
  CHECK(names(graph.would_cycle(id("X"), id("A"))) == "X A X");
}

TEST_CASE("Graph: an ID nobody mentions has no links") {
  const Graph graph({});
  CHECK(names(graph.blocks(id("X"))) == "");
  CHECK(names(graph.blocked_by(id("X"))) == "");
  CHECK(names(graph.would_cycle(id("X"), id("Y"))) == "");
}

TEST_CASE("Graph counts a repeated need once") {
  const std::vector<Item> items = {todo("A", {"B", "C", "B"}), todo("B"),
                                   todo("C")};
  const Graph graph(items);
  CHECK(names(graph.blocked_by(id("A"))) == "B C");
  CHECK(names(graph.blocks(id("B"))) == "A");
}

TEST_CASE("Graph::would_cycle returns the cycle") {
  const std::vector<Item> items = {todo("A", {"B"}), todo("B", {"C"}),
                                   todo("C"), todo("D")};
  const Graph graph(items);
  CHECK(names(graph.would_cycle(id("C"), id("A"))) == "C A B C");
  CHECK(names(graph.would_cycle(id("B"), id("A"))) == "B A B");
  CHECK(names(graph.would_cycle(id("A"), id("C"))) == "");
  CHECK(names(graph.would_cycle(id("D"), id("A"))) == "");
}

TEST_CASE("Graph::would_cycle: an item can't need itself") {
  const std::vector<Item> items = {todo("A")};
  CHECK(names(Graph(items).would_cycle(id("A"), id("A"))) == "A A");
}

TEST_CASE("Graph::would_cycle also goes through done items") {
  const std::vector<Item> items = {item("A", Status::done, {"B"}), todo("B")};
  CHECK(names(Graph(items).would_cycle(id("B"), id("A"))) == "B A B");
}

TEST_CASE("Graph::would_cycle returns a shortest cycle") {
  // From A to D: through B and C, or straight through E.
  const std::vector<Item> items = {todo("A", {"B", "E"}), todo("B", {"C"}),
                                   todo("C", {"D"}), todo("E", {"D"}),
                                   todo("D")};
  CHECK(names(Graph(items).would_cycle(id("D"), id("A"))) == "D A E D");
}

TEST_CASE("Graph::would_cycle copes with a cycle that's already there") {
  const std::vector<Item> items = {todo("A", {"B"}), todo("B", {"A"}),
                                   todo("C")};
  const Graph graph(items);
  CHECK(names(graph.would_cycle(id("C"), id("A"))) == "");
  CHECK(names(graph.would_cycle(id("A"), id("B"))) == "A B A");
}

TEST_CASE("Graph::would_cycle follows a very long chain") {
  // Deep enough to overflow the stack if it were recursive.
  std::mt19937_64 rng(5);
  std::vector<Item> items;
  items.reserve(100'000);
  for (int i = 0; i < 100'000; ++i) {
    items.push_back({.id = Id::generate(rng, {}), .status = Status::todo});
  }
  for (std::size_t i = 1; i < items.size(); ++i) {
    items[i - 1].needs = {items[i].id};
  }
  const Graph graph(items);
  const std::vector<Id> cycle =
      graph.would_cycle(items.back().id, items.front().id);
  CHECK(cycle.size() == items.size() + 1);
}
