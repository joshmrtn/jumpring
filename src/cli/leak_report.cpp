#include "cli/leak_report.hpp"

#include "cli/item_lines.hpp"
#include "core/id.hpp"
#include "core/mentions.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace jumpring {

std::string leak_report(std::string_view name, std::string_view text,
                        std::span<const Leak> leaks, const Snapshot& snapshot,
                        const PrefixTable& ids) {
  std::string report;
  std::size_t line = 1;
  std::size_t counted = 0; // how much of `text` is in `line`
  for (const Leak& leak : leaks) {
    line += static_cast<std::size_t>(std::ranges::count(
        text.substr(counted, leak.position - counted), '\n'));
    counted = leak.position;
    // Editors and terminals can open file:line.
    const std::string place =
        (name.empty() ? "line " : std::string(name) + ":") +
        std::to_string(line);
    for (const Id& id : leak.items) {
      report += place + ": " + std::string(leak.text) + " -> " +
                item_line(snapshot, ids, id) + "\n";
    }
  }
  return report + std::to_string(leaks.size()) +
         (leaks.size() == 1 ? " leak" : " leaks") +
         ": only you can look up these items, so write what they say "
         "instead\n";
}

} // namespace jumpring
