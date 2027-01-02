#pragma once

#include "cli/args.hpp"
#include "cli/run.hpp"
#include "cli/scope.hpp"
#include "core/date.hpp"
#include "core/graph.hpp"
#include "core/item.hpp"
#include "core/prefix_table.hpp"
#include "store/items.hpp"

#include <cstddef>
#include <string>
#include <string_view>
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

// For a command that has loaded the items and made the scope itself.
ListSource list_source(Scope scope, LoadedItems loaded);

// Loads the items, without their descriptions and comments. Throws JrError if
// the scope can't be used: see read_scope().
ListSource load_list(const Invocation& invocation, const Args& args);

// Like load_list(), but the items are whole. Slower: it reads every item file.
ListSource load_full_list(const Invocation& invocation, const Args& args);

// Whether the item can be worked on today. As in org, SCHEDULED is the day to
// start; its time of day doesn't matter.
bool is_ready(const Item& item, const Graph& graph, const Date& today);

enum class ListColumns {
  all,
  todos, // without kind and status: for a list of only open TODOs
};

// Sorts `items`, which point into `source`, and prints the first `max_rows` as
// a table. Stderr says if there are more, and which files have problems.
// `see_more` is what to use to see more of them.
Output write_list(const ListSource& source, std::vector<const Item*> items,
                  std::size_t max_rows, ListColumns columns,
                  std::string_view see_more = "-n");

} // namespace jumpring
