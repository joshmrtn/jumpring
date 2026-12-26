#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/item_list.hpp"
#include "cli/priority_value.hpp"
#include "cli/run.hpp"
#include "core/error.hpp"
#include "core/item.hpp"
#include "core/item_order.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

constexpr std::array ls_flags = {
    FlagSpec{.name = "--local", .kind = FlagKind::toggle},
    FlagSpec{.name = "--proj", .kind = FlagKind::list},
    FlagSpec{.name = "--open", .kind = FlagKind::toggle},
    FlagSpec{.name = "--notes", .kind = FlagKind::toggle},
    FlagSpec{.name = "--done", .kind = FlagKind::toggle},
    FlagSpec{.name = "--dropped", .kind = FlagKind::toggle},
    FlagSpec{.name = "--all", .kind = FlagKind::toggle},
    FlagSpec{.name = "-p", .kind = FlagKind::value},
    FlagSpec{.name = "-n", .kind = FlagKind::value},
};

// Which items to list, apart from the scope.
struct Filter {
  std::string_view flag = {}; // --done, say; empty for the open items
  std::optional<int> priority = {};

  [[nodiscard]] bool contains(const Item& item) const {
    return fits_flag(item) && fits_priority(item);
  }

private:
  [[nodiscard]] bool fits_flag(const Item& item) const {
    if (flag == "--all") {
      return true;
    }
    if (flag == "--done") {
      return item.status == Status::done;
    }
    if (flag == "--dropped") {
      return item.status == Status::dropped;
    }
    if (flag == "--open") {
      return is_open(item) && item.kind == Kind::todo;
    }
    if (flag == "--notes") {
      return is_open(item) && item.kind == Kind::note;
    }
    return is_open(item);
  }

  // As in org, a TODO without a priority has the default one. Notes don't:
  // -p 2 would list them all.
  [[nodiscard]] bool fits_priority(const Item& item) const {
    if (!priority) {
      return true;
    }
    return item.kind == Kind::note ? item.priority == priority
                                   : effective_priority(item) == *priority;
  }
};

Filter read_filter(const Args& args) {
  Filter filter{.priority = priority_value(args)};
  for (const std::string_view flag :
       {"--open", "--notes", "--done", "--dropped", "--all"}) {
    if (!args.has(flag)) {
      continue;
    }
    if (!filter.flag.empty()) {
      throw JrError(std::string(filter.flag) + " and " + std::string(flag) +
                        " can't be used together; --all shows everything",
                    ExitCode::invalid);
    }
    filter.flag = flag;
  }
  return filter;
}

Output ls(Context& context, const Args& args) {
  refuse_positionals(args, "ls");
  const std::size_t max_rows = row_limit(args);
  const Filter filter = read_filter(args);
  const ListSource source = load_list(context.invocation, args);

  std::vector<const Item*> items; // into the source
  for (const Item& item : source.loaded.snapshot.items()) {
    if (filter.contains(item) && source.scope.contains(item)) {
      items.push_back(&item);
    }
  }
  return write_list(source, std::move(items), max_rows, ListColumns::all);
}

} // namespace

Command ls_command() {
  return {.name = "ls", .flags = ls_flags, .handler = ls};
}

} // namespace jumpring
