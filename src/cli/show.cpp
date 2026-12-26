#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/findings.hpp"
#include "cli/item_lines.hpp"
#include "cli/open_store.hpp"
#include "cli/run.hpp"
#include "core/error.hpp"
#include "core/finding.hpp"
#include "core/graph.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"

#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace jumpring {

namespace {

const std::string& id_argument(const Args& args) {
  if (args.positionals.size() > 1) {
    throw JrError("show takes one ID", ExitCode::invalid);
  }
  if (args.positionals.empty() || args.positionals.front().empty()) {
    throw JrError("show needs an ID: jr show A48 (did your shell eat a #? "
                  "Leave it out, or put quotes around the ID)",
                  ExitCode::invalid);
  }
  return args.positionals.front();
}

// Done or dropped. An item that's missing or can't be read isn't, as far as
// anyone knows.
bool is_finished(const Snapshot& snapshot, const Id& id) {
  const Item* const item = snapshot.find(id);
  return item != nullptr &&
         (item->status == Status::done || item->status == Status::dropped);
}

// The unfinished items that `id` waits for, and those that wait for it. As org
// comments, so that the whole output is still an org file.
std::string neighbor_lines(const Snapshot& snapshot, const PrefixTable& ids,
                           const Id& id) {
  if (is_finished(snapshot, id)) {
    return "";
  }
  const Graph graph(snapshot.items());
  std::string lines;
  for (const Id& needed : graph.blocked_by(id)) {
    lines += "# blocked by: " + item_line(snapshot, ids, needed) + "\n";
  }
  for (const Id& blocked : graph.blocks(id)) {
    if (!is_finished(snapshot, blocked)) {
      lines += "# blocks: " + item_line(snapshot, ids, blocked) + "\n";
    }
  }
  return lines;
}

// What's wrong with the item's file, one problem per line.
std::string warnings(const std::vector<Finding>& findings, const Id& id) {
  std::string lines;
  for (const Finding& finding : findings) {
    if (finding.item == id) {
      lines += warning_line(finding);
    }
  }
  return lines;
}

Output show(Context& context, const Args& args) {
  const std::string& text = id_argument(args);
  const Invocation& invocation = context.invocation;
  const StoreLayout store = open_store(invocation);
  const LoadedItems loaded = load_metadata(store, invocation.now);
  const PrefixTable ids = loaded.snapshot.prefix_table();
  const Id id = find_id(loaded.snapshot, ids, text);

  // The file as it is, even if it's damaged: seeing it is the first step to
  // repairing it.
  Output output{.err = warnings(loaded.findings, id)};
  std::string file;
  try {
    file = read_item_text(store, id);
  } catch (const std::system_error& error) {
    output.err += std::string("error: ") + error.what() + "\n";
    output.exit_code = ExitCode::failed;
    return output;
  }
  const std::string neighbors = neighbor_lines(loaded.snapshot, ids, id);
  output.out = neighbors.empty() ? file : neighbors + "\n" + file;
  return output;
}

constexpr std::string_view show_usage =
    R"(jr show ID
    Print an item in full, with what blocks it and what it blocks.
)";

constexpr std::string_view show_details =
    R"(ID is what the lists show, such as A48. More characters of the full ID work
too, and so does a # in front if it's in quotes: '#A48'.

The output is the item's org file. Above it, "# blocked by" lines name the
unfinished items it waits for, and "# blocks" lines those that wait for it.
If the file is damaged, stderr says what's wrong.
)";

} // namespace

Command show_command() {
  return {.name = "show",
          .flags = {},
          .handler = show,
          .usage = show_usage,
          .details = show_details};
}

} // namespace jumpring
