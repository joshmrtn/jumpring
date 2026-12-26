#pragma once

#include "cli/args.hpp"
#include "cli/run.hpp"
#include "cli/scope.hpp"
#include "core/item.hpp"
#include "core/prefix_table.hpp"
#include "store/items.hpp"

#include <cstddef>
#include <string>
#include <vector>

// What the commands that list items have in common.
namespace jumpring {

// Throws JrError if there's anything but flags. `command` is its name.
void refuse_positionals(const Args& args, const std::string& command);

// How many items to show at most: -n, or 20. Throws JrError if -n isn't a
// number from 1 up.
std::size_t row_limit(const Args& args);

// What a list is made from.
struct ListSource {
  Scope scope; // from --proj and --local
  LoadedItems loaded;
  PrefixTable ids;
};

// Loads the items, without their descriptions and comments. Throws JrError if
// the scope can't be used: see read_scope().
ListSource load_list(const Invocation& invocation, const Args& args);

enum class ListColumns {
  all,
  todos, // without kind and status: for a list of only open TODOs
};

// Sorts `items`, which point into `source`, and prints the first `max_rows` as
// a table. Stderr says if there are more, and which files have problems.
Output write_list(const ListSource& source, std::vector<const Item*> items,
                  std::size_t max_rows, ListColumns columns);

} // namespace jumpring
