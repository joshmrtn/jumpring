#include "cli/hook/changes.hpp"

#include "cli/item_lines.hpp"
#include "cli/open_store.hpp"
#include "cli/session.hpp"
#include "core/prefix_table.hpp"
#include "core/utf8.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "store/seen.hpp"

#include <cstddef>
#include <string>
#include <utility>

namespace jumpring {

HookAnswer tell_changes(const Invocation& there, const HookEvent& event) {
  // A git pull in the store, say, can change any number of items.
  constexpr std::size_t max_items = 10;
  // In characters, for each item. Cuts off only very long titles, which would
  // leave no room for the other items.
  constexpr std::size_t max_line = 200;

  const StoreLayout store = open_store(there);
  const std::string key = session_key(there, event.session);
  const SeenItems seen = load_seen(store, key);
  if (seen.empty()) {
    return {};
  }
  const LoadedItems loaded = load_metadata(store, there.now);
  NewVersions changed;
  for (const auto& [id, old] : seen) {
    // Not there if the item's file is gone or can't be read.
    const auto hash = loaded.hashes.find(id);
    if (hash != loaded.hashes.end() && hash->second != old.hash) {
      changed.emplace(
          id, NewVersion{.old_hash = old.hash, .new_hash = hash->second});
    }
  }
  if (changed.empty()) {
    return {};
  }

  const PrefixTable ids = loaded.snapshot.prefix_table();
  std::string text = "Changed since you last saw ";
  text += changed.size() == 1 ? "it" : "them";
  text += "; jr show has the details:\n";
  NewVersions listed; // the others come with the next message
  for (const auto& [id, version] : changed) {
    if (listed.size() == max_items) {
      text +=
          "  and " + std::to_string(changed.size() - listed.size()) + " more\n";
      break;
    }
    text += "  " + shorten_utf8(item_line(loaded.snapshot, ids, id), max_line) +
            "\n";
    listed.emplace(id, version);
  }
  return {
      .kind = HookAnswer::Kind::add_context,
      .text = std::move(text),
      .after_print = [store, key, listed = std::move(listed), now = there.now] {
        // Not add_seen(): after a compaction, the title alone doesn't bring an
        // item back into the context.
        update_seen(store, key, listed, now);
      }};
}

} // namespace jumpring
