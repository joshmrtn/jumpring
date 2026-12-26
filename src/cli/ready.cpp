#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/item_list.hpp"
#include "cli/run.hpp"
#include "core/date.hpp"
#include "core/graph.hpp"
#include "core/item.hpp"
#include "core/timestamp.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

constexpr std::array ready_flags = {
    FlagSpec{.name = "--local", .kind = FlagKind::toggle},
    FlagSpec{.name = "--proj", .kind = FlagKind::list},
    FlagSpec{.name = "--due", .kind = FlagKind::toggle},
    FlagSpec{.name = "-n", .kind = FlagKind::value},
};

// Whether the item is scheduled or due today or earlier.
bool has_come_due(const Item& item, const Date& today) {
  const auto has_come = [&](const std::optional<Timestamp>& time) {
    return time && time->date <= today;
  };
  return has_come(item.scheduled) || has_come(item.deadline);
}

Output ready(Context& context, const Args& args) {
  refuse_positionals(args, "ready");
  const std::size_t max_rows = row_limit(args);
  const bool only_due = args.has("--due");
  const Date& today = context.invocation.today;
  const ListSource source = load_list(context.invocation, args);
  // Of all items: one outside the scope can block one in it.
  const Graph graph(source.loaded.snapshot.items());

  std::vector<const Item*> items; // into the source
  for (const Item& item : source.loaded.snapshot.items()) {
    if (source.scope.contains(item) && is_ready(item, graph, today) &&
        (!only_due || has_come_due(item, today))) {
      items.push_back(&item);
    }
  }
  return write_list(source, std::move(items), max_rows, ListColumns::todos);
}

} // namespace

Command ready_command() {
  return {.name = "ready", .flags = ready_flags, .handler = ready};
}

} // namespace jumpring
