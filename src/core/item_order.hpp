#pragma once

#include "core/item.hpp"

namespace jumpring {

// Whether `a` goes above `b` in a list. TODOs go first: by priority (none
// counts as 2, org's default), then the earliest deadline, then the oldest.
// Notes follow, the newest first. Items without a date go below those with one,
// and the ID decides if all else is the same.
bool goes_above(const Item& a, const Item& b);

} // namespace jumpring
