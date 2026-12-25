#include "store/registry.hpp"

#include "core/error.hpp"
#include "platform/platform.hpp"
#include "store/fs.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

namespace {

JrError changed_meanwhile() {
  return {"projects.org was changed by another program just now; try again",
          ExitCode::busy};
}

// Whether these are the same projects, in the same order. The order of their
// roots doesn't matter: a project can have several lines, and new roots go on
// the first one.
bool same_projects(std::vector<Project> a, std::vector<Project> b) {
  for (std::vector<Project>* projects : {&a, &b}) {
    for (Project& project : *projects) {
      std::ranges::sort(project.roots);
    }
  }
  return a == b;
}

// Replaces `old_text`, the file's text, with `new_text`, if that reads back as
// `expected` and has no more findings than `old_findings`. `name` is the
// project that changed, for the message.
void save(const StoreLayout& store, std::string_view old_text,
          std::string_view new_text, const std::vector<Project>& expected,
          std::size_t old_findings, const std::string& name) {
  const ParsedRegistry saved = parse_registry(new_text);
  if (!same_projects(saved.projects, expected) ||
      saved.findings.size() > old_findings) {
    throw JrError("can't save project " + name +
                      " in projects.org: it would read back differently, as "
                      "when a name has a quote in it or a path has :PRIVATE:",
                  ExitCode::invalid);
  }
  if (new_text != old_text) {
    atomic_write(store.projects, new_text, store.cache, [&] {
      if (read_if_exists(store.projects) != old_text) {
        throw changed_meanwhile();
      }
    });
  }
}

bool have_common_entry(const std::vector<std::string>& a,
                       const std::vector<std::string>& b) {
  return std::ranges::find_first_of(a, b) != a.end();
}

} // namespace

ParsedRegistry load_registry(const StoreLayout& store) {
  return parse_registry(read_file(store.projects));
}

void save_new_project(const StoreLayout& store, const Project& project,
                      const WriteLock& /*lock*/) {
  const std::string text = read_file(store.projects);
  ParsedRegistry registry = parse_registry(text);
  for (const Project& other : registry.projects) {
    // Another line with the same name would add to that project.
    if (other.name == project.name) {
      throw JrError("project " + project.name +
                        " is already in projects.org; try again",
                    ExitCode::busy);
    }
    if (have_common_entry(other.roots, project.roots) ||
        have_common_entry(other.paths, project.paths)) {
      throw JrError("the repo of project " + project.name +
                        " is already in projects.org, as project " +
                        other.name + "; try again",
                    ExitCode::busy);
    }
  }
  registry.projects.push_back(project);
  save(store, text, add_project(text, project), registry.projects,
       registry.findings.size(), project.name);
}

void save_roots(const StoreLayout& store, const std::string& name,
                const std::vector<std::string>& roots,
                const WriteLock& /*lock*/) {
  const std::string text = read_file(store.projects);
  ParsedRegistry registry = parse_registry(text);
  const auto project =
      std::ranges::find(registry.projects, name, &Project::name);
  const std::optional<std::string> new_text = add_roots(text, name, roots);
  if (project == registry.projects.end() || !new_text) {
    throw JrError("project " + name +
                      " is no longer in projects.org; try again",
                  ExitCode::busy);
  }
  for (const std::string& root : roots) {
    if (std::ranges::find(project->roots, root) != project->roots.end()) {
      continue;
    }
    for (const Project& other : registry.projects) {
      if (std::ranges::find(other.roots, root) != other.roots.end()) {
        throw JrError("root " + root +
                          " is already in projects.org, in "
                          "project " +
                          other.name + "; try again",
                      ExitCode::busy);
      }
    }
    project->roots.push_back(root);
  }
  save(store, text, *new_text, registry.projects, registry.findings.size(),
       name);
}

} // namespace jumpring
