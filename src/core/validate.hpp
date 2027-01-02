#pragma once

#include "core/finding.hpp"
#include "core/id.hpp"
#include "core/registry.hpp"
#include "core/snapshot.hpp"

#include <string>
#include <vector>

namespace jumpring {

// Checks the rules that items must follow, alone and together, and returns
// what breaks them, in order of item ID, and then the cycles. Every dependency
// on a cycle is a finding of its own, but those of the same or overlapping
// cycles have the same message and fix: show these only once. What's wrong with
// the text of a file isn't in here: parse_item() reports that.
std::vector<Finding> validate(const Snapshot& snapshot);

// The projects that items are in but `registry` doesn't have, sorted by name.
// One warning each, not one per item: after a rename by hand, all items of a
// project have the same problem.
//
// After those, the projects that attached paths name but `registry` doesn't
// have: an error for each item and project, as each item needs its own repair.
std::vector<Finding> unknown_projects(const Snapshot& snapshot,
                                      const ParsedRegistry& registry);

// A note for each of `projects` that no item or attached file is in. That can
// be a repo added by mistake. Only right if all item files could be read
// without problems: a project's name can be in a part that couldn't.
std::vector<Finding> unused_projects(const Snapshot& snapshot,
                                     const std::vector<Project>& projects);

// The command that gives an item other attached paths. --file replaces them
// all.
std::string replace_files_command(const Id& item);

} // namespace jumpring
