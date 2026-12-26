#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/item_list.hpp"
#include "cli/run.hpp"
#include "cli/scope.hpp"
#include "core/date.hpp"
#include "core/graph.hpp"
#include "core/item.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

// The open items in the scope. Each is in exactly one of these.
struct OpenItems {
  std::vector<const Item*> ready = {};
  std::size_t blocked = 0;
  std::size_t later = 0; // not blocked, but scheduled after today
  std::size_t notes = 0;
};

OpenItems sort_out(const ListSource& source, const Date& today) {
  // Of all items: one outside the scope can block one in it.
  const Graph graph(source.loaded.snapshot.items());
  OpenItems open;
  for (const Item& item : source.loaded.snapshot.items()) {
    if (!is_open(item) || !source.scope.contains(item)) {
      continue;
    }
    if (item.kind == Kind::note) {
      ++open.notes;
    } else if (is_ready(item, graph, today)) {
      open.ready.push_back(&item);
    } else if (!graph.blocked_by(item.id).empty()) {
      ++open.blocked;
    } else {
      ++open.later;
    }
  }
  return open;
}

// "webapp + global: 5 ready, 3 blocked, 1 scheduled for later, 2 notes"
std::string counts_line(const Scope& scope, const OpenItems& open) {
  std::string line;
  for (const std::string& project : scope.projects) {
    line += project + " + ";
  }
  line += "global: " + std::to_string(open.ready.size()) + " ready, ";
  line += std::to_string(open.blocked) + " blocked, ";
  line += std::to_string(open.later) + " scheduled for later, ";
  line += std::to_string(open.notes) + (open.notes == 1 ? " note" : " notes");
  return line + "\n";
}

} // namespace

Output overview(Context& context) {
  constexpr std::size_t max_rows = 10;
  const ListSource source = load_list(context.invocation, Args{});
  OpenItems open = sort_out(source, context.invocation.today);
  const std::string counts = counts_line(source.scope, open);
  Output output = write_list(source, std::move(open.ready), max_rows,
                             ListColumns::todos, "jr ready -n");
  output.out.insert(0, counts);
  return output;
}

} // namespace jumpring
