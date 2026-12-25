#pragma once

#include "core/finding.hpp"
#include "core/snapshot.hpp"

#include <string>

// Helpers for commands that show findings, or could cause new ones.
namespace jumpring {

// "warning: ", what's wrong and how to fix it, ending in a newline.
std::string warning_line(const Finding& finding);

// Compares what validate() finds in the store as it is and as it would be after
// a change. Call this before saving the change.
//
// Throws JrError if the change adds an error. Returns a line for each warning
// it adds, to show once the change is saved. Problems that were there before
// don't count: otherwise one of them would block every change, even its own
// repair.
std::string check_change(const Snapshot& before, const Snapshot& after);

} // namespace jumpring
