#pragma once

#include <filesystem>
#include <optional>

namespace jumpring {

// The repo that `path` is in: the closest directory with a .git in it, starting
// at `path` itself. Null if there is none. `path` can be a file, and doesn't
// have to exist.
//
// .git is a directory, or a file in a worktree or submodule: those count as
// repos of their own here. What's in it isn't checked, and git isn't run.
//
// `path` must be absolute, without any "..". Don't use lexically_normal() for
// that on Windows: it breaks network paths (\\server\share).
std::optional<std::filesystem::path>
find_repo(const std::filesystem::path& path);

} // namespace jumpring
