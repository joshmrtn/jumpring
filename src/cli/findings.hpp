#pragma once

#include "core/finding.hpp"
#include "core/id.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"

#include <string>
#include <vector>

// Helpers for commands that show findings, or could cause new ones.
namespace jumpring {

// "warning: ", what's wrong and how to fix it, ending in a newline.
std::string warning_line(const Finding& finding);

// A line for each of SavedItem::removed.
std::string removed_lines(const std::vector<std::string>& removed);

// Compares what validate() finds in the store as it is and as it would be after
// a change to the item `changed`. Call this before saving the change.
//
// Throws JrError if the change adds an error. Returns a line for each warning
// it adds, to show once the change is saved. An error or warning about another
// item, such as one that needs the changed item, starts with that item's ID.
// Problems that were there before don't count: otherwise one of them would
// block every change, even its own repair.
std::string check_change(const Snapshot& before, const Snapshot& after,
                         const Id& changed);

// Throws JrError if `item` can't need `need` because that already needs `item`,
// directly or through others. check_change() would refuse it too, but can't
// tell which dependencies of the cycle are in the store: only removing one of
// those helps. So call this first, for each dependency that's new.
void check_cycle(const Snapshot& snapshot, const PrefixTable& ids,
                 const Id& item, const Id& need);

} // namespace jumpring
