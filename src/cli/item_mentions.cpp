#include "cli/item_mentions.hpp"

#include "cli/item_lines.hpp"
#include "core/error.hpp"
#include "core/id.hpp"
#include "core/mentions.hpp"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace jumpring {

void check_mentions(const Snapshot& snapshot, const PrefixTable& ids,
                    std::string_view text, const std::string& what) {
  const std::vector<Mention> unresolved = expand_mentions(text, ids).unresolved;
  if (unresolved.empty()) {
    return;
  }
  std::string message = "can't save these mentions in " + what + ":";
  std::optional<ExitCode> code; // the first one's
  std::vector<std::string_view> seen;
  for (const Mention& mention : unresolved) {
    if (std::ranges::find(seen, mention.handle) != seen.end()) {
      continue;
    }
    seen.push_back(mention.handle);
    const JrError error =
        no_single_match(snapshot, ids, '#' + std::string(mention.handle));
    message += '\n';
    message += error.what();
    code = code.value_or(error.code());
  }
  message += "\nIf one isn't meant as a mention, mark it as code: =#" +
             std::string(seen.front()) + "=";
  throw JrError(message, code.value_or(ExitCode::invalid));
}

std::string expand_item_mentions(const Snapshot& snapshot,
                                 const PrefixTable& ids, Item& item) {
  std::string lines;
  std::vector<Id> seen;
  const auto expand = [&](std::string& text) {
    ExpandedMentions result = expand_mentions(text, ids);
    for (const Mention& mention : result.expanded) {
      const Id id = ids.resolve(mention.handle).front();
      if (std::ranges::find(seen, id) == seen.end()) {
        seen.push_back(id);
        lines += '#' + std::string(mention.handle) + " -> " +
                 item_line(snapshot, ids, id) + '\n';
      }
    }
    text = std::move(result.text); // last: the handles point into the old text
  };
  expand(item.description);
  for (Comment& comment : item.comments) {
    expand(comment.body);
  }
  return lines;
}

} // namespace jumpring
