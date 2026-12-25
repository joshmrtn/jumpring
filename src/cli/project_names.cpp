#include "cli/project_names.hpp"

#include "core/error.hpp"
#include "core/finding.hpp"
#include "core/org_lines.hpp"
#include "store/repo.hpp"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace jumpring {

namespace {

[[noreturn]] void refuse(const std::string& message) {
  throw JrError(message, ExitCode::invalid);
}

// Says that there's no project called `name`, and which ones there are.
std::string unknown_project(const ParsedRegistry& registry,
                            const std::string& name) {
  std::set<std::string> known; // sorted
  for (const Project& project : registry.projects) {
    known.insert(project.name);
  }
  std::string message = "there's no project called \"" + name +
                        "\"; projects.org has " +
                        (known.empty() ? "none yet" : "these:");
  for (const std::string& other : known) {
    message += "\n  " + other;
  }
  // The project may be on a line that can't be read.
  for (const Finding& finding : registry.findings) {
    message += "\n" + finding.message + " (" + finding.fix + ")";
  }
  return message;
}

// "project webapp", or "projects webapp, fork" if several have one of `roots`.
// Empty if none has.
std::string projects_with(const ParsedRegistry& registry,
                          const std::vector<std::string>& roots) {
  std::string names;
  bool several = false;
  for (const Project& project : registry.projects) {
    if (std::ranges::find_first_of(project.roots, roots) ==
        project.roots.end()) {
      continue;
    }
    several = !names.empty();
    names += (several ? ", " : "") + project.name;
  }
  if (names.empty()) {
    return "";
  }
  return (several ? "projects " : "project ") + names;
}

} // namespace

std::optional<std::vector<std::string>> project_names(const Args& args) {
  if (!args.has("--proj") && !args.has("--global")) {
    return std::nullopt;
  }
  bool none = args.has("--global");
  std::vector<std::string> names;
  for (const std::string& text : args.values("--proj")) {
    const std::string name(trim(text));
    if (name.empty()) {
      refuse("the project name is empty");
    }
    if (name == "none") {
      none = true;
    } else if (std::ranges::find(names, name) == names.end()) {
      names.push_back(name);
    }
  }
  if (none && !names.empty()) {
    refuse("--global and --proj none mean no project, so they can't be used "
           "with --proj " +
           names.front());
  }
  return names;
}

std::vector<std::string> unknown_names(const ParsedRegistry& registry,
                                       const std::vector<std::string>& names) {
  std::vector<std::string> result;
  for (const std::string& name : names) {
    if (std::ranges::find(registry.projects, name, &Project::name) ==
        registry.projects.end()) {
      result.push_back(name);
    }
  }
  return result;
}

std::optional<CurrentRepo> current_repo(const Invocation& invocation) {
  const std::optional<std::filesystem::path> repo = find_repo(invocation.cwd);
  if (!repo) {
    return std::nullopt;
  }
  return CurrentRepo{.roots = invocation.root_commits(*repo)};
}

std::optional<Project> new_project(const ParsedRegistry& registry,
                                   const std::vector<std::string>& names,
                                   const std::optional<CurrentRepo>& repo) {
  const std::vector<std::string> unknown = unknown_names(registry, names);
  if (unknown.empty()) {
    return std::nullopt;
  }
  const std::string& name = unknown.front();
  if (std::ranges::find(unknown, "all") != unknown.end()) {
    refuse("a project can't be called \"all\": --proj all means every project");
  }
  if (!repo) {
    refuse(unknown_project(registry, name));
  }
  const std::vector<std::string> roots =
      repo->roots.value_or(std::vector<std::string>());
  if (const std::string known = projects_with(registry, roots);
      !known.empty()) {
    refuse(unknown_project(registry, name) + "\nThis repo is in " + known +
           ".");
  }
  if (roots.empty()) {
    refuse(unknown_project(registry, name) +
           "\nThis repo can't be added as a new project yet: " +
           (repo->roots ? "it has no commits"
                        : "it's a shallow clone, without its first commits") +
           ". Use --global, or a project that's there.");
  }
  if (unknown.size() > 1) {
    refuse("there are no projects called \"" + name + "\" and \"" + unknown[1] +
           "\", and jr can only add this repo under one name");
  }
  return Project{.name = name, .roots = roots};
}

} // namespace jumpring
