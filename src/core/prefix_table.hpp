#pragma once

#include "core/id.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

// Every ID in the store, sorted, to turn short handles into IDs and back.
class PrefixTable {
public:
  // Takes IDs in any order; duplicates are dropped.
  explicit PrefixTable(std::vector<Id> ids);

  // Every ID that starts with `prefix`, in either case. Empty: not found.
  // One: the match. More: ambiguous, and these are the candidates. Text that
  // can't start an ID (or is empty) finds nothing. The result points into
  // this table: don't keep it longer than the table.
  [[nodiscard]] std::span<const Id> resolve(std::string_view prefix) const;

  // The shortest prefix of `id` that no other ID in the table shares, at
  // least 3 characters. `id` itself needn't be in the table.
  [[nodiscard]] std::string handle(const Id& id) const;

  // Sorted, as Id::generate() needs them.
  [[nodiscard]] std::span<const Id> ids() const { return ids_; }

private:
  std::vector<Id> ids_;
};

} // namespace jumpring
