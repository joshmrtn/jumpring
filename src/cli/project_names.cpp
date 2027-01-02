#include "cli/project_names.hpp"

#include "cli/findings.hpp"
#include "core/error.hpp"
#include "core/file_path.hpp"
#include "core/finding.hpp"
#include "core/org_lines.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"
#include "store/repo.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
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

// "project webapp", or "projects webapp, fork" if there are several.
std::string listed(const std::vector<std::string>& names) {
  std::string result = names.size() > 1 ? "projects " : "project ";
  for (std::size_t i = 0; i < names.size(); ++i) {
    result += (i == 0 ? "" : ", ") + names[i];
  }
  return result;
}

// Why no new project can have this name. Empty if one can.
std::string name_problem(const std::string& name) {
  const std::string start = "a project can't be called \"" + name + "\": ";
  if (name == "all") {
    return start + "--proj all means every project";
  }
  if (name == "none") {
    return start + "--proj none means no project";
  }
  if (name == "global") {
    return start + "that's what lists call items without a project";
  }
  // NAME:path in :FILES: ends the name at the first colon, and there's no way
  // to write a quote in projects.org.
  if (name.find_first_of(":\"") != std::string::npos) {
    return start + "names can't have a colon or a double quote";
  }
  return "";
}

// The name of the repo's folder. Empty at the root of a drive.
std::string folder_name(const CurrentRepo& repo) {
  const std::u8string name = repo.path.filename().u8string();
  return std::string(trim(std::string(name.begin(), name.end())));
}

// Why a repo can't be recognized, if root_commits() gave none.
const char*
no_roots_reason(const std::optional<std::vector<std::string>>& roots) {
  return roots ? "it has no commits"
               : "it's a shallow clone, without its first commits";
}

// Says that no project has the repo.
const char* no_project_hint(const ParsedRegistry& registry) {
  if (registry.findings.empty()) {
    return "this repo has no project yet; jr add registers it\n";
  }
  // Don't suggest jr add: it could register the repo a second time.
  return "found no project for this repo, but projects.org has lines that "
         "can't be read\n";
}

// The repo at `path` has `new_roots`, and `known` are the projects that have
// the ones from before.
Finding changed_root(const Invocation& invocation,
                     const std::filesystem::path& path,
                     const std::vector<std::string>& new_roots,
                     const std::vector<std::string>& known) {
  std::string roots;
  for (const std::string& root : new_roots) {
    roots += " " + root;
  }
  // With several projects, jr add asks which one to use.
  const std::string fix =
      known.size() == 1
          ? "add this to " + known.front() +
                "'s line in projects.org:" + roots +
                " (jr add does that here, without --proj or --global)"
          : "add this to the line of the one it belongs to in projects.org:" +
                roots;
  return {.severity = Severity::warning,
          .key = "changed-root",
          .message = "root changed at " + shown_path(path, invocation.home) +
                     ", which was in " + listed(known),
          .fix = fix + "; or if it's another repo now, add its first item "
                       "with: jr add TITLE --proj NEWNAME"};
}

} // namespace

std::vector<std::string> projects_with(const ParsedRegistry& registry,
                                       const std::vector<std::string>& roots) {
  std::vector<std::string> names;
  for (const Project& project : registry.projects) {
    if (std::ranges::find_first_of(project.roots, roots) !=
        project.roots.end()) {
      names.push_back(project.name);
    }
  }
  return names;
}

std::string shown_path(const std::filesystem::path& path,
                       const std::filesystem::path& home) {
  std::filesystem::path shown = path;
  if (!home.empty()) {
    const std::filesystem::path below = path.lexically_relative(home);
    if (below == ".") {
      shown = "~";
    } else if (!below.empty() && *below.begin() != "..") {
      shown = "~" / below;
    }
  }
  const std::u8string text = shown.generic_u8string();
  return {text.begin(), text.end()};
}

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

void check_known(const ParsedRegistry& registry,
                 const std::vector<std::string>& names) {
  if (const std::vector<std::string> unknown = unknown_names(registry, names);
      !unknown.empty()) {
    refuse(unknown_project(registry, unknown.front()));
  }
}

std::optional<CurrentRepo> current_repo(const Invocation& invocation,
                                        const StoreLayout& store) {
  const std::optional<std::filesystem::path> repo = find_repo(invocation.cwd);
  if (!repo) {
    return std::nullopt;
  }
  // Not in the braces below: if it throws there, g++ 11 leaks the members that
  // were already initialized.
  std::optional<std::vector<std::string>> roots =
      invocation.root_commits(*repo);
  const bool is_linked = !std::filesystem::is_directory(*repo / ".git");
  return CurrentRepo{.path = *repo,
                     .is_linked = is_linked,
                     .roots = std::move(roots),
                     .last_roots = known_roots(load_path_cache(store), *repo)
                                       .value_or(std::vector<std::string>())};
}

std::vector<std::string>
default_projects(const ParsedRegistry& registry,
                 const std::optional<CurrentRepo>& repo) {
  if (!repo) {
    return {};
  }
  const std::vector<std::string> roots =
      repo->roots.value_or(std::vector<std::string>());
  if (roots.empty()) {
    refuse("jr can't recognize this repo yet: " +
           std::string(no_roots_reason(repo->roots)) +
           "; use --proj with a project that's there, or --global");
  }
  std::vector<std::string> known = projects_with(registry, roots);
  if (known.empty()) {
    known = projects_with(registry, repo->last_roots);
    if (known.size() > 1) {
      std::string message =
          "this repo's root changed, and it was in " + listed(known) +
          "; choose one with --proj NAME, and add this to its line in "
          "projects.org to keep the repo there:";
      for (const std::string& root : roots) {
        message += " " + root;
      }
      refuse(message);
    }
  }
  if (known.size() > 1) {
    refuse("this repo is in " + listed(known) +
           "; choose one with --proj NAME");
  }
  if (!known.empty()) {
    return known;
  }

  // It's new. Only take a name that the user would expect.
  const std::string start = "jr doesn't know this repo, and ";
  const std::string end = "; name it with --proj NAME";
  if (repo->is_linked) {
    refuse(start + "won't name it after a worktree or submodule" + end);
  }
  const std::string folder = folder_name(*repo);
  if (folder.empty()) {
    refuse(start + "its folder has no name" + end);
  }
  if (const std::string problem = name_problem(folder); !problem.empty()) {
    refuse(start + "can't name it after its folder: " + problem + end);
  }
  std::vector<std::string> names = {folder};
  if (unknown_names(registry, names).empty()) {
    // Another repo, or this one with its history rewritten.
    refuse(start + "there's a project called \"" + folder +
           "\" already, with other first commits; use --proj with a new name "
           "to add this repo, or --proj " +
           quote(folder) + " if the item belongs there");
  }
  return names;
}

bool has_unknown_roots(const ParsedRegistry& registry,
                       const CurrentRepo& repo) {
  return repo.roots && !repo.roots->empty() &&
         projects_with(registry, *repo.roots).empty();
}

std::string changed_root_line(const Invocation& invocation,
                              const CurrentRepo& repo,
                              const std::string& project) {
  return "root changed at " + shown_path(repo.path, invocation.home) +
         "; added to project " + project + "\n";
}

std::optional<std::vector<std::string>>
repo_roots(const Invocation& invocation, const StoreLayout& store,
           const std::filesystem::path& repo) {
  std::optional<std::vector<std::string>> roots =
      known_roots(load_path_cache(store), repo);
  if (roots && !roots->empty()) {
    return roots;
  }
  roots = invocation.root_commits(repo);
  if (roots && !roots->empty()) {
    remember_repo(store, {.path = repo, .roots = *roots});
  }
  return roots;
}

CurrentProjects current_projects(const Invocation& invocation,
                                 const StoreLayout& store,
                                 const ParsedRegistry& registry) {
  const std::optional<std::filesystem::path> repo = find_repo(invocation.cwd);
  if (!repo) {
    return {};
  }
  const std::optional<std::vector<std::string>> roots =
      repo_roots(invocation, store, *repo);
  if (!roots || roots->empty()) {
    return {.names = {},
            .hint = "jr can't recognize this repo yet: " +
                    std::string(no_roots_reason(roots)) +
                    "; use --proj NAME to see a project\n"};
  }
  std::vector<std::string> names = projects_with(registry, *roots);
  if (names.empty()) {
    std::string hint = no_project_hint(registry);
    for (const Finding& finding : registry.findings) {
      hint += warning_line(finding);
    }
    return {.names = {}, .hint = std::move(hint)};
  }
  return {.names = std::move(names)};
}

RepoProblems find_repo_problems(const Invocation& invocation,
                                const StoreLayout& store,
                                const ParsedRegistry& registry) {
  std::optional<CurrentRepo> repo;
  try {
    repo = current_repo(invocation, store);
  } catch (const std::runtime_error& error) { // JrError or std::system_error
    return {.hint = "warning: can't check the current repo: " +
                    std::string(error.what()) + "\n"};
  }
  if (!repo) {
    return {};
  }
  if (!repo->roots || repo->roots->empty()) {
    return {.hint = "jr can't recognize this repo yet: " +
                    std::string(no_roots_reason(repo->roots)) + "\n"};
  }
  if (!has_unknown_roots(registry, *repo)) {
    return {};
  }
  const std::vector<std::string> known =
      projects_with(registry, repo->last_roots);
  // The new root can be on a line that can't be read.
  if (known.empty() || !registry.findings.empty()) {
    return {.hint = no_project_hint(registry)};
  }
  return {.changed_root =
              changed_root(invocation, repo->path, *repo->roots, known)};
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
    refuse(name_problem("all"));
  }
  if (!repo) {
    refuse(unknown_project(registry, name));
  }
  const std::vector<std::string> roots =
      repo->roots.value_or(std::vector<std::string>());
  if (const std::vector<std::string> known = projects_with(registry, roots);
      !known.empty()) {
    refuse(unknown_project(registry, name) + "\nThis repo is in " +
           listed(known) + ".");
  }
  if (roots.empty()) {
    refuse(unknown_project(registry, name) +
           "\nThis repo can't be added as a new project yet: " +
           no_roots_reason(repo->roots) +
           ". Use --global, or a project that's there.");
  }
  if (unknown.size() > 1) {
    refuse("there are no projects called \"" + name + "\" and \"" + unknown[1] +
           "\", and jr can only add this repo under one name");
  }
  if (const std::string problem = name_problem(name); !problem.empty()) {
    refuse(problem);
  }
  return Project{.name = name, .roots = roots};
}

} // namespace jumpring
