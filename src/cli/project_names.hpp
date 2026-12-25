#pragma once

#include "cli/args.hpp"
#include "cli/run.hpp"
#include "core/registry.hpp"

#include <optional>
#include <string>
#include <vector>

// Helpers for commands that take --proj to say which projects an item is in.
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

// The repo that jr was started in.
struct CurrentRepo {
  std::string folder; // its name; empty at the root of a drive
  // .git is a file: this is a worktree or a submodule.
  bool is_linked = false;
  // From root_commits(): null for a shallow clone, empty without commits.
  std::optional<std::vector<std::string>> roots;
};

// Null outside a repo. Runs git inside one, so call this before taking the
// lock, and only if it's needed.
std::optional<CurrentRepo> current_repo(const Invocation& invocation);

// The projects of an item when neither --proj nor --global was given: the
// current repo's, or none outside a repo. For a repo that no project has, it's
// the folder's name, which new_project() then registers.
//
// Throws JrError if the user has to choose: several projects have the repo, its
// first commits aren't there, or it's new and the folder's name is taken, can't
// be used, or is that of a worktree or submodule.
std::vector<std::string>
default_projects(const ParsedRegistry& registry,
                 const std::optional<CurrentRepo>& repo);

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
