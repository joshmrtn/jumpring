#pragma once

#include "core/item.hpp"

namespace jumpring {

// The item's priority, 1 to 3. None counts as 2, org's default.
int effective_priority(const Item& item);

// Whether `a` goes above `b` in a list. Open TODOs go first: by priority, then
// the earliest deadline, then the oldest. Notes follow, the newest first. Done
// and dropped items of both kinds come last, the last closed first. Items
// without a date go below those with one, and the ID decides if all else is the
// same.
bool goes_above(const Item& a, const Item& b);

} // namespace jumpring
