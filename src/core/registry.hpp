#pragma once

#include "core/finding.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The text of projects.org, which says which repos belong to which project:
//
//   #+JR_FORMAT: 1
//   - webapp :: 1f0c...e2 90ab...17
//   - notes :: :PRIVATE: 77de...05
//   - "My Docs" :: ~/projects/My Docs
//
// One line per project, as an org list, so that a union merge of two changed
// files never breaks one apart. Lines that start with # are comments.
namespace jumpring {

// Whether this is a commit hash in full, as git writes them: in lower case, 40
// digits, or 64 in a SHA-256 repo.
bool is_hash(std::string_view text);

struct Project {
  std::string name;
  // Hashes of root commits, in full: a repo with one of these is the project's.
  std::vector<std::string> roots = {};
  // Repos without commits when they were added, as written in the file. They
  // can start with ~, and are only right on the computer that added them.
  std::vector<std::string> paths = {};
  bool is_private = false; // its repo may mention items

  bool operator==(const Project&) const = default;
};

struct ParsedRegistry {
  std::vector<Project> projects = {}; // in file order, each name once
  std::vector<Finding> findings = {}; // only warnings
};

// Reads projects.org. Lines with the same name are one project with all of
// their values: a union merge leaves two if both sides changed the project.
// It's private if any of them says so.
//
// A line or value that can't be read is reported and left out.
ParsedRegistry parse_registry(std::string_view text);

// `text` with a line for `project` at the end.
//
// Before saving, check that it reads back with the new project. Some can't be
// written: a name with a quote in it, or a path that ends in a space or has
// :PRIVATE: or a hash as one of its words.
std::string add_project(std::string_view text, const Project& project);

// `text` with `roots` added to the first line of the project called `name`,
// except those the project has. All other text stays as it is. Nothing if
// there's no such project.
std::optional<std::string> add_roots(std::string_view text,
                                     std::string_view name,
                                     const std::vector<std::string>& roots);

} // namespace jumpring
