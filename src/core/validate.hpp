#pragma once

#include "core/finding.hpp"
#include "core/snapshot.hpp"

#include <vector>

namespace jumpring {

// Checks the rules that items must follow, alone and together, and returns
// what breaks them, in order of item ID, and then the cycles. Every dependency
// on a cycle is a finding of its own, but those of the same or overlapping
// cycles have the same message and fix: show these only once. What's wrong with
// the text of a file isn't in here: parse_item() reports that.
std::vector<Finding> validate(const Snapshot& snapshot);

} // namespace jumpring
