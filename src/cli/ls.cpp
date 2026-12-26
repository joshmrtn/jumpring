#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/findings.hpp"
#include "cli/open_store.hpp"
#include "cli/run.hpp"
#include "cli/scope.hpp"
#include "core/error.hpp"
#include "core/finding.hpp"
#include "core/item.hpp"
#include "core/item_order.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"
#include "core/table.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace jumpring {

namespace {

constexpr std::array ls_flags = {
    FlagSpec{.name = "--local", .kind = FlagKind::toggle},
    FlagSpec{.name = "--proj", .kind = FlagKind::list},
    FlagSpec{.name = "-n", .kind = FlagKind::value},
};

// How many items to show at most.
std::size_t limit(const Args& args) {
  constexpr std::size_t default_limit = 20;
  const std::optional<std::string> text = args.value("-n");
  if (!text) {
    return default_limit;
  }
  std::size_t result = 0;
  const char* const end = text->data() + text->size();
  const auto [stop, error] = std::from_chars(text->data(), end, result);
  if (error != std::errc() || stop != end || result == 0) {
    throw JrError("-n must be a number from 1 up: how many items to show",
                  ExitCode::invalid);
  }
  return result;
}

bool is_open(const Item& item) {
  return item.status == Status::todo || item.status == Status::none;
}

std::string_view status_cell(Status status) {
  switch (status) {
  case Status::none:
    return "";
  case Status::todo:
    return "TODO";
  case Status::done:
    return "DONE";
  case Status::dropped:
    return "DROPPED";
  }
  return "";
}

std::string project_cell(const Item& item) {
  if (item.projects.empty()) {
    return "global";
  }
  std::string cell;
  for (const std::string& project : item.projects) {
    cell += (cell.empty() ? "" : ", ") + project;
  }
  return cell;
}

std::vector<std::string> row(const Item& item, const PrefixTable& ids) {
  return {ids.handle(item.id),
          item.kind == Kind::note ? "note" : "todo",
          std::string(status_cell(item.status)),
          item.priority ? std::to_string(*item.priority) : "",
          item.deadline ? item.deadline->date.text() : "",
          project_cell(item),
          item.title,
          item.summary.value_or("")};
}

// "A48, B7Q"
std::string joined(const std::set<std::string>& handles) {
  std::string list;
  for (const std::string& handle : handles) {
    list += (list.empty() ? "" : ", ") + handle;
  }
  return list;
}

// Says which files have problems: their items may be missing from the list, or
// be in it with a wrong project, say. Not only the listed ones, since the
// problem may be why an item isn't there.
std::string problem_lines(const LoadedItems& loaded, const PrefixTable& ids) {
  std::string lines;
  // Sets, because a file can have several findings.
  std::set<std::string> unreadable;
  std::set<std::string> damaged;
  for (const Finding& finding : loaded.findings) {
    if (!finding.item) {
      lines += warning_line(finding);
    } else if (loaded.snapshot.is_unreadable(*finding.item)) {
      unreadable.insert(ids.handle(*finding.item));
    } else if (finding.severity != Severity::note) {
      damaged.insert(ids.handle(*finding.item));
    }
  }
  const std::string advice = "; jr show says what's wrong\n";
  if (!unreadable.empty()) {
    lines += "warning: can't read " + joined(unreadable) + advice;
  }
  if (!damaged.empty()) {
    lines += "warning: problems in " + joined(damaged) + advice;
  }
  return lines;
}

Output ls(Context& context, const Args& args) {
  if (!args.positionals.empty()) {
    const std::string& text = args.positionals.front();
    throw JrError("ls takes only flags; use --proj " + text +
                      " for a project, or jr show for an item",
                  ExitCode::invalid);
  }
  const std::size_t max_rows = limit(args);
  const Invocation& invocation = context.invocation;
  const StoreLayout store = open_store(invocation);
  const Scope scope = read_scope(invocation, store, args);
  const LoadedItems loaded = load_metadata(store, invocation.now);
  const PrefixTable ids = loaded.snapshot.prefix_table();

  std::vector<const Item*> items; // into the snapshot
  for (const Item& item : loaded.snapshot.items()) {
    if (is_open(item) && scope.contains(item)) {
      items.push_back(&item);
    }
  }
  std::ranges::sort(
      items, [](const Item* a, const Item* b) { return goes_above(*a, *b); });

  Output output{.err = scope.hint + problem_lines(loaded, ids)};
  if (items.size() > max_rows) {
    output.err += std::to_string(max_rows) + " of " +
                  std::to_string(items.size()) + " shown; use -n for more\n";
    items.resize(max_rows);
  }
  // Only ever add fields at the end: agents and scripts may count on the order.
  Table table{.name = "items",
              .fields = {"id", "kind", "status", "priority", "due", "project",
                         "title", "summary"}};
  for (const Item* const item : items) {
    table.rows.push_back(row(*item, ids));
  }
  output.out = write_table(table);
  return output;
}

} // namespace

Command ls_command() {
  return {.name = "ls", .flags = ls_flags, .handler = ls};
}

} // namespace jumpring
