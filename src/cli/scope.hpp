#pragma once

#include "cli/args.hpp"
#include "cli/run.hpp"
#include "core/item.hpp"
#include "store/layout.hpp"

#include <string>
#include <vector>

namespace jumpring {

// Which projects a list is about.
struct Scope {
  bool every_project = false;
  std::vector<std::string> projects = {};
  bool global = true;    // the items without a project too
  std::string hint = {}; // from current_projects(), for stderr

  [[nodiscard]] bool contains(const Item& item) const;
};

// What --proj and --local say. Without --proj it's the current repo, and only
// the global items outside one. --proj all is everything, and --proj none only
// the global items. --local leaves out the global ones.
//
// Throws JrError if a project isn't in projects.org, or if nothing would be
// left to list.
Scope read_scope(const Invocation& invocation, const StoreLayout& store,
                 const Args& args);

} // namespace jumpring
