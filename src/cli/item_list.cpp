#include "cli/item_list.hpp"

#include "cli/args.hpp"
#include "cli/findings.hpp"
#include "cli/open_store.hpp"
#include "cli/run.hpp"
#include "cli/scope.hpp"
#include "core/date.hpp"
#include "core/error.hpp"
#include "core/finding.hpp"
#include "core/graph.hpp"
#include "core/item.hpp"
#include "core/item_order.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"
#include "core/table.hpp"
#include "core/utf8.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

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

std::vector<std::string> row(const Item& item, const PrefixTable& ids,
                             ListColumns columns) {
  // In characters. Long enough for any normal title or summary, so that only a
  // text that would flood the list is cut off. jr show prints it in full.
  constexpr std::size_t max_text = 200;
  std::vector<std::string> cells = {ids.handle(item.id)};
  if (columns == ListColumns::all) {
    cells.emplace_back(item.kind == Kind::note ? "note" : "todo");
    cells.emplace_back(status_cell(item.status));
  }
  cells.push_back(item.priority ? std::to_string(*item.priority) : "");
  cells.push_back(item.deadline ? item.deadline->date.text() : "");
  cells.push_back(project_cell(item));
  cells.push_back(shorten_utf8(item.title, max_text));
  cells.push_back(shorten_utf8(item.summary.value_or(""), max_text));
  return cells;
}

// Only ever add fields at the end: agents and scripts may count on the order.
std::vector<std::string> fields(ListColumns columns) {
  if (columns == ListColumns::todos) {
    return {"id", "priority", "due", "project", "title", "summary"};
  }
  return {"id",  "kind",    "status", "priority",
          "due", "project", "title",  "summary"};
}

// "A4K, B7Q"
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

} // namespace

void refuse_positionals(const Args& args, const std::string& command) {
  if (!args.positionals.empty()) {
    throw JrError(command + " takes only flags; use --proj " +
                      args.positionals.front() +
                      " for a project, or jr show for an item",
                  ExitCode::invalid);
  }
}

std::size_t row_limit(const Args& args) {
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

ListSource list_source(Scope scope, LoadedItems loaded) {
  PrefixTable ids = loaded.snapshot.prefix_table();
  return {.scope = std::move(scope),
          .loaded = std::move(loaded),
          .ids = std::move(ids)};
}

ListSource load_list(const Invocation& invocation, const Args& args) {
  const StoreLayout store = open_store(invocation);
  Scope scope = read_scope(invocation, store, args);
  return list_source(std::move(scope), load_metadata(store, invocation.now));
}

ListSource load_full_list(const Invocation& invocation, const Args& args) {
  const StoreLayout store = open_store(invocation);
  Scope scope = read_scope(invocation, store, args);
  return list_source(std::move(scope), load_items(store.items));
}

bool is_ready(const Item& item, const Graph& graph, const Date& today) {
  return item.kind == Kind::todo && item.status == Status::todo &&
         !(item.scheduled && item.scheduled->date > today) &&
         graph.blocked_by(item.id).empty();
}

Output write_list(const ListSource& source, std::vector<const Item*> items,
                  std::size_t max_rows, ListColumns columns,
                  std::string_view see_more) {
  std::ranges::sort(
      items, [](const Item* a, const Item* b) { return goes_above(*a, *b); });

  Output output{.err = source.scope.hint +
                       problem_lines(source.loaded, source.ids)};
  if (items.size() > max_rows) {
    output.err += std::to_string(max_rows) + " of " +
                  std::to_string(items.size()) + " shown; use " +
                  std::string(see_more) + " for more\n";
    items.resize(max_rows);
  }
  Table table{.name = "items", .fields = fields(columns)};
  for (const Item* const item : items) {
    table.rows.push_back(row(*item, source.ids, columns));
  }
  output.out = write_table(table);
  return output;
}

} // namespace jumpring
