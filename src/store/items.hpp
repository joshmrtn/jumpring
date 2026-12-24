#pragma once

#include "core/finding.hpp"
#include "core/snapshot.hpp"

#include <filesystem>
#include <vector>

namespace jumpring {

struct LoadedItems {
  Snapshot snapshot;
  // What's wrong with the files, in order of their names. validate() has the
  // rest: what's wrong with the items.
  std::vector<Finding> findings = {};
};

// Reads every item file in `dir`. One bad file never stops the others from
// loading: it's reported, and its ID is marked unreadable in the snapshot.
//
// Files that don't end in ".org", or start with a dot, are ignored: editors
// put their own files next to the one being edited. Any other name than an ID
// in upper case is reported.
//
// Needs no lock: a file is replaced as a whole, and one that's deleted during
// this is left out. Throws std::system_error if `dir` can't be listed.
LoadedItems load_items(const std::filesystem::path& dir);

} // namespace jumpring
