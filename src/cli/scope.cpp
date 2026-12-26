#include "cli/scope.hpp"

#include "cli/project_names.hpp"
#include "core/error.hpp"
#include "core/registry.hpp"
#include "store/registry.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace jumpring {

namespace {

[[noreturn]] void refuse(const std::string& message) {
  throw JrError(message, ExitCode::invalid);
}

} // namespace

bool Scope::contains(const Item& item) const {
  if (item.projects.empty()) {
    return global;
  }
  return every_project || std::ranges::find_first_of(item.projects, projects) !=
                              item.projects.end();
}

Scope read_scope(const Invocation& invocation, const StoreLayout& store,
                 const Args& args) {
  const bool local = args.has("--local");
  const std::optional<std::vector<std::string>> names = project_names(args);
  if (!names) {
    CurrentProjects current =
        current_projects(invocation, store, load_registry(store));
    if (local && current.names.empty() && current.hint.empty()) {
      refuse("--local needs a repo, or a project from --proj");
    }
    return {.projects = std::move(current.names),
            .global = !local,
            .hint = std::move(current.hint)};
  }
  if (std::ranges::find(*names, "all") != names->end()) {
    for (const std::string& name : *names) {
      if (name != "all") {
        refuse("--proj all means every project, so it can't be used with "
               "--proj " +
               name);
      }
    }
    return {.every_project = true, .global = !local};
  }
  if (local && names->empty()) {
    refuse("--local leaves out the global items, and there's nothing else in "
           "--proj none");
  }
  check_known(load_registry(store), *names);
  return {.projects = *names, .global = !local};
}

} // namespace jumpring
