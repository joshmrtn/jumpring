#include "core/prefix_table.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <utility>

namespace jumpring {
namespace {

std::size_t shared_length(const Id& a, const Id& b) {
  const std::string_view text = a.text();
  const auto end = std::ranges::mismatch(text, b.text()).in1;
  return static_cast<std::size_t>(std::distance(text.begin(), end));
}

} // namespace

PrefixTable::PrefixTable(std::vector<Id> ids) : ids_(std::move(ids)) {
  std::ranges::sort(ids_);
  const auto duplicates = std::ranges::unique(ids_);
  ids_.erase(duplicates.begin(), duplicates.end());
}

std::span<const Id> PrefixTable::resolve(std::string_view prefix) const {
  if (prefix.empty() || prefix.size() > Id::length) {
    return {};
  }
  // A48 covers the IDs from A4800000 to A48ZZZZZ. Id::parse() checks the
  // characters and handles lower case.
  const std::size_t missing = Id::length - prefix.size();
  const std::optional<Id> lowest =
      Id::parse(std::string(prefix) + std::string(missing, '0'));
  const std::optional<Id> highest =
      Id::parse(std::string(prefix) + std::string(missing, 'Z'));
  if (!lowest || !highest) {
    return {};
  }
  return {std::ranges::lower_bound(ids_, *lowest),
          std::ranges::upper_bound(ids_, *highest)};
}

std::string PrefixTable::handle(const Id& id) const {
  // In sorted order, the IDs sharing the longest prefix with `id` are right
  // next to it, so only the neighbours matter.
  const auto [before_end, after] = std::ranges::equal_range(ids_, id);
  std::size_t shared = 0;
  if (before_end != ids_.begin()) {
    shared = std::max(shared, shared_length(id, *std::prev(before_end)));
  }
  if (after != ids_.end()) {
    shared = std::max(shared, shared_length(id, *after));
  }
  // One character past what's shared tells them apart.
  const std::size_t length = std::max(shared + 1, Id::min_handle_length);
  return std::string(id.text().substr(0, length));
}

} // namespace jumpring
