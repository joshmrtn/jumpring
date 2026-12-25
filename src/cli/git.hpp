#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace jumpring {

// The hashes of the commits without a parent that HEAD comes from, sorted.
// Almost always one; more if separate histories were merged. If the current
// branch has no commits yet, those of all branches; none in a new repo. They
// stay the same when a repo is moved, renamed or cloned, so they tell which
// repo it is.
//
// `repo` is the directory with .git in it. In a shallow clone, the result is
// where its history was cut off, not where it began: check for that first.
//
// Throws JrError if git isn't installed or can't read the repo, or refuses to
// because it belongs to someone else.
std::vector<std::string> root_commits(const std::filesystem::path& repo);

} // namespace jumpring
