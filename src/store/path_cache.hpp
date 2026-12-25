#pragma once

#include "store/layout.hpp"

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Remembers which repo is at which path on this computer, so that jr can tell
// without running git.
namespace jumpring {

struct KnownRepo {
  std::filesystem::path path; // absolute, from find_repo()
  // From root_commits(), when git last ran there. Not the project's name, which
  // can change in projects.org: look the project up by these. Empty if there
  // were no commits.
  std::vector<std::string> roots;

  bool operator==(const KnownRepo&) const = default;
};

// The cache as text: a line with the version, then for each repo its roots, a
// tab, its path, a zero character and a newline. A path can have anything in it
// but a zero character, even newlines on POSIX.
//
// Throws std::system_error if a path isn't valid Unicode, which Windows allows.
std::string write_path_cache(std::span<const KnownRepo> repos);

// Reads what write_path_cache() wrote. Nothing if any of it is damaged or it's
// from another version.
std::optional<std::vector<KnownRepo>> parse_path_cache(std::string_view text);

// The repos in the store's cache file. None if it's missing, damaged or can't
// be read.
std::vector<KnownRepo> load_path_cache(const StoreLayout& store);

// The roots of the repo at `path`, going by same_path(). Null if it's unknown.
std::optional<std::vector<std::string>>
known_roots(std::span<const KnownRepo> repos,
            const std::filesystem::path& path);

// Puts `repo` in the store's cache file, instead of what was known about its
// path. Writes nothing if that's the same.
//
// If the repo was moved, its old path is forgotten: a new repo may come there.
// That's when another path has the same roots and no .git any more.
//
// Needs no lock: if two processes do this at once, the last one wins, and the
// other repo is added the next time git runs there. Only the roots it had
// before are lost then, so a change of them can go unnoticed. Does nothing if
// the file can't be read or written: a command that did its work shouldn't fail
// because of a cache.
void remember_repo(const StoreLayout& store, const KnownRepo& repo);

} // namespace jumpring
