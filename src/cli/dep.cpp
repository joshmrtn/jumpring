#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/findings.hpp"
#include "cli/item_lines.hpp"
#include "cli/open_store.hpp"
#include "cli/run.hpp"
#include "core/error.hpp"
#include "core/graph.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

constexpr std::string_view examples =
    "jr dep A48 needs B7Q, or: jr dep A48 rm B7Q";

// The arguments, with the IDs as they were typed.
struct Change {
  std::string item;
  bool add; // "needs", not "rm"
  std::string need;
};

Change read_change(const Args& args) {
  const std::vector<std::string>& words = args.positionals;
  if (words.size() != 3 || words[0].empty() || words[2].empty()) {
    throw JrError("dep takes two IDs: " + std::string(examples) +
                      " (did your shell eat a #? Leave it out, or put quotes "
                      "around the ID)",
                  ExitCode::invalid);
  }
  if (words[1] != "needs" && words[1] != "rm") {
    throw JrError("dep can't do \"" + words[1] +
                      "\", only needs and rm: " + std::string(examples),
                  ExitCode::invalid);
  }
  return {.item = words[0], .add = words[1] == "needs", .need = words[2]};
}

// Every ID in the store, and what `item` needs. That can be an item that
// doesn't exist, after a merge or a hand edit, and rm must find it too.
PrefixTable with_needs(const PrefixTable& ids, const Item& item) {
  std::vector<Id> all(ids.ids().begin(), ids.ids().end());
  all.insert(all.end(), item.needs.begin(), item.needs.end());
  return PrefixTable(std::move(all));
}

// Throws JrError if `item` can't need `need` because that already needs `item`,
// directly or through others. check_change() would refuse it too, but can't
// tell which dependencies of the cycle are in the store: only removing one of
// those helps.
void check_cycle(const Snapshot& snapshot, const PrefixTable& ids,
                 const Id& item, const Id& need) {
  if (item == need) {
    return; // not a cycle to validate(), which has a clearer message
  }
  const std::vector<Id> cycle = Graph(snapshot.items()).would_cycle(item, need);
  if (cycle.empty()) {
    return;
  }
  std::string path = ids.handle(cycle.front());
  std::string commands;
  for (std::size_t i = 1; i < cycle.size(); ++i) {
    path += " -> " + ids.handle(cycle[i]);
    if (i > 1) { // the first dependency is the new one
      commands += (commands.empty() ? "" : ", ") + std::string("jr dep ") +
                  ids.handle(cycle[i - 1]) + " rm " + ids.handle(cycle[i]);
    }
  }
  throw JrError("this would be a cycle: " + path + "; first run" +
                    (cycle.size() > 3 ? " one of: " : ": ") + commands,
                ExitCode::invalid);
}

// The item, and below it everything it needs, finished or not.
std::string lines(const Snapshot& snapshot, const PrefixTable& ids,
                  const Item& item) {
  std::string text = item_line(snapshot, ids, item.id) + "\n";
  for (const Id& need : item.needs) {
    text += "  needs " + item_line(snapshot, ids, need) + "\n";
  }
  return text;
}

Output dep(Context& context, const Args& args) {
  const Change change = read_change(args);
  const Invocation& invocation = context.invocation;
  const StoreLayout store = open_store(invocation);
  const WriteLock lock(store.lock);
  const Snapshot before = load_metadata(store, invocation.now).snapshot;
  const PrefixTable ids = before.prefix_table();
  const Id id = find_id(before, ids, change.item);
  const Item old = read_item(store, id);
  const Id need =
      find_id(before, change.add ? ids : with_needs(ids, old), change.need);

  const bool has_need = std::ranges::find(old.needs, need) != old.needs.end();
  if (has_need == change.add) {
    return {.out = lines(before, ids, old),
            .err = ids.handle(id) +
                   (change.add ? " already needs " : " doesn't need ") +
                   ids.handle(need) + "\n"};
  }

  Item item = old;
  if (change.add) {
    check_cycle(before, ids, id, need);
    item.needs.push_back(need);
  } else {
    std::erase(item.needs, need); // a hand edit can have it twice
  }
  const Snapshot after = before.with(item);
  const std::string warnings = check_change(before, after, id);
  save_item(store, old, item, lock);
  return {.out = lines(after, ids, item), .err = warnings};
}

constexpr std::string_view dep_usage =
    R"(jr dep ID needs ID | jr dep ID rm ID
    Make an item wait for another, or no longer.
)";

constexpr std::string_view dep_details =
    R"(After jr dep A48 needs B7Q, jr ready leaves out A48 until B7Q is done or
dropped. jr dep A48 rm B7Q undoes that. Both print A48 and all it needs.

Items can't wait for each other in a circle: the error then says what to remove
first. Notes and items that repeat are never done, so nothing can need them, and
a note can't need anything.

To add an item that needs others: jr add TITLE --needs ID.
)";

} // namespace

Command dep_command() {
  return {.name = "dep",
          .flags = {},
          .handler = dep,
          .usage = dep_usage,
          .details = dep_details};
}

} // namespace jumpring
