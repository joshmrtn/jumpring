#pragma once

#include "cli/args.hpp"
#include "cli/run.hpp"
#include "core/file_path.hpp"
#include "core/finding.hpp"
#include "core/item.hpp"
#include "core/registry.hpp"
#include "core/snapshot.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

// The paths that --file gives, each one once. Empty for --file none, or without
// the flag. `home` is the user's own directory, or empty if it isn't known.
//
// They're stored in one form, whatever the shell made of them: without "." and
// "..", with forward slashes on Windows, and with ~/ for a full path in `home`,
// since shells replace the ~ themselves.
//
// Throws JrError for a path that can't be stored. Whether it exists, and its
// project does, is for check_files() to say.
std::vector<FilePath> file_values(const Args& args,
                                  const std::filesystem::path& home);

// The repos in the path cache, and the one that jr was started in. If the cache
// doesn't have that one, this runs git and remembers it, so call this before
// taking the lock. If git fails, it's left out: the change may not need it.
std::vector<KnownRepo> known_repos(const Invocation& invocation,
                                   const StoreLayout& store);

// The files and directories in `repo` that `text` names, each one once, as
// --file takes them. Only words with a dot or a slash in them count, so that
// "docs" in a sentence isn't taken for the directory: "docs/" is.
std::vector<std::string> named_files(std::string_view text,
                                     const std::filesystem::path& repo);

// Where a path on this computer is, for is_attached().
struct PathPlace {
  struct Repo {
    std::filesystem::path dir;
    std::vector<std::string> projects;
  };
  std::filesystem::path path; // absolute
  std::filesystem::path home; // empty if it isn't known
  std::vector<Repo> repos;    // those that `path` is in
};

// Whether the item is attached to the path, or to a directory above it.
bool is_attached(const Item& item, const PathPlace& place);

// What check_files() goes by.
struct KnownPlaces {
  ParsedRegistry registry;
  std::vector<KnownRepo> repos; // on this computer
  std::filesystem::path home;   // empty if it isn't known
};

// Throws JrError if one of the item's paths doesn't exist, or is in a project
// that projects.org doesn't have. A path in a repo only has to be in one of the
// copies on this computer: another may have another branch checked out.
//
// `old` is the item before the change, or null for a new one. The paths and
// projects it has already, however they're written, are fine, even if they're
// wrong: that's no reason to refuse a change that repairs something else.
//
// Returns a line for stderr for each path that can't be checked, since the repo
// isn't on this computer or jr hasn't seen it there.
std::string check_files(const Item& item, const Item* old,
                        const KnownPlaces& places);

// A warning for each attached path in the store that doesn't exist. Leaves out
// items that are done or dropped, and paths that can't be checked on this
// computer.
std::vector<Finding> missing_paths(const Snapshot& snapshot,
                                   const KnownPlaces& places);

} // namespace jumpring
