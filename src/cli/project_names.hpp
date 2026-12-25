#pragma once

#include "cli/args.hpp"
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

// Throws JrError if there's no project called `name`, with a message that lists
// those there are, and any lines of projects.org that can't be read.
void check_known(const ParsedRegistry& registry, const std::string& name);

} // namespace jumpring
