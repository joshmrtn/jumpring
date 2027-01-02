#pragma once

#include "cli/args.hpp"
#include "cli/run.hpp"
#include "core/finding.hpp"
#include "core/registry.hpp"
#include "store/layout.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Helpers for commands that take --proj, or go by the repo jr was started in.
namespace jumpring {

// The names that --proj gives, each one once. Empty for --proj none or
// --global: the item is in no project. Null if neither flag was given.
//
// Throws JrError if a name is empty, or if there are names and "none" too. It
// doesn't check that the projects exist.
std::optional<std::vector<std::string>> project_names(const Args& args);

// The names that no project has, in the same order.
std::vector<std::string> unknown_names(const ParsedRegistry& registry,
                                       const std::vector<std::string>& names);

// Throws JrError if no project has one of `names`. The message lists the
// projects there are.
void check_known(const ParsedRegistry& registry,
                 const std::vector<std::string>& names);

// The repo that jr was started in.
struct CurrentRepo {
  std::filesystem::path path; // from find_repo()
  // .git is a file: this is a worktree or a submodule.
  bool is_linked = false;
  // From root_commits(): null for a shallow clone, empty without commits.
  std::optional<std::vector<std::string>> roots;
  // Those of the repo that was at this path when jr last remembered it. Empty
  // if there was none.
  std::vector<std::string> last_roots = {};
};

// Null outside a repo. Runs git inside one, so call this before taking the
// lock, and only if it's needed.
std::optional<CurrentRepo> current_repo(const Invocation& invocation,
                                        const StoreLayout& store);

// The projects of an item when neither --proj nor --global was given: the
// current repo's, or none outside a repo. For a repo that no project has, it's
// the folder's name, which new_project() then registers.
//
// If no project has the repo's root commits, but one has those it had before,
// that's still its project: the history was rewritten, or this is a branch with
// a history of its own. has_unknown_roots() is true then.
//
// Throws JrError if the user has to choose: several projects have the repo, its
// first commits aren't there, or it's new and the folder's name is taken, can't
// be used, or is that of a worktree or submodule.
std::vector<std::string>
default_projects(const ParsedRegistry& registry,
                 const std::optional<CurrentRepo>& repo);

// Whether no project has the repo's root commits, though it has some.
bool has_unknown_roots(const ParsedRegistry& registry, const CurrentRepo& repo);

// "root changed at ~/projects/webapp; added to project webapp", as a line for
// stderr.
std::string changed_root_line(const Invocation& invocation,
                              const CurrentRepo& repo,
                              const std::string& project);

// `path` with forward slashes, and with ~ for the home directory.
std::string shown_path(const std::filesystem::path& path,
                       const std::filesystem::path& home);

// The root commits of the repo at `repo`, which find_repo() found. From the
// path cache if it has them. Else this runs git, and remembers them. Null for a
// shallow clone, empty without commits.
//
// Throws JrError if git is needed but fails.
std::optional<std::vector<std::string>>
repo_roots(const Invocation& invocation, const StoreLayout& store,
           const std::filesystem::path& repo);

// The projects that have one of these root commits. Several for forks.
std::vector<std::string> projects_with(const ParsedRegistry& registry,
                                       const std::vector<std::string>& roots);

// The projects of the repo that jr was started in, for commands that only read.
struct CurrentProjects {
  // Empty outside a repo. Several if they share a root commit, as forks do:
  // reading doesn't need to choose one.
  std::vector<std::string> names;
  // Lines for stderr if jr is in a repo but found no project for it. Else
  // empty.
  std::string hint = {};
};

// Goes by the root commits in the path cache. Only runs git if the cache
// doesn't have the repo, and then remembers it. Never changes projects.org, and
// doesn't notice if the root commits have changed since: `add` does.
//
// Throws JrError if git is needed but fails.
CurrentProjects current_projects(const Invocation& invocation,
                                 const StoreLayout& store,
                                 const ParsedRegistry& registry);

// What jr check has to say about the repo that jr was started in.
struct RepoProblems {
  // If its root commits have changed, so that it isn't in its project any more.
  std::optional<Finding> changed_root = {};
  // A line for stderr if the repo has no project, or if that can't be told.
  // Else empty.
  std::string hint = {};
};

// Always runs git inside a repo, but changes nothing: neither projects.org nor
// the path cache, where the old root commits are the only sign of the change.
//
// Doesn't throw if git fails: the hint says so.
RepoProblems find_repo_problems(const Invocation& invocation,
                                const StoreLayout& store,
                                const ParsedRegistry& registry);

// The project to register, so that an item can be in all of `names`: the
// current repo, under the name that isn't known yet. Null if all are known.
//
// Throws JrError if that can't be done: outside a repo, if the repo is in a
// project already or its first commits aren't there, or if the name can't be
// used. The message lists the projects there are.
std::optional<Project> new_project(const ParsedRegistry& registry,
                                   const std::vector<std::string>& names,
                                   const std::optional<CurrentRepo>& repo);

} // namespace jumpring
