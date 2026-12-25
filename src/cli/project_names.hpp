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
  // From root_commits(): null for a shallow clone, empty without commits.
  std::optional<std::vector<std::string>> roots;
};

// Null outside a repo. Runs git inside one, so call this before taking the
// lock, and only if it's needed.
std::optional<CurrentRepo> current_repo(const Invocation& invocation);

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
