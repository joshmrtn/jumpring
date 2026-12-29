#include "cli/item_lines.hpp"

#include "cli/args.hpp"
#include "core/error.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

namespace {

std::string_view status_word(Status status) {
  switch (status) {
  case Status::none:
    return "note";
  case Status::todo:
    return "TODO";
  case Status::done:
    return "DONE";
  case Status::dropped:
    return "DROPPED";
  }
  return "";
}

// What `text` can stand for, with or without a # in front.
std::span<const Id> find_matches(const PrefixTable& ids,
                                 std::string_view text) {
  if (text.starts_with('#')) {
    text.remove_prefix(1);
  }
  return ids.resolve(text);
}

} // namespace

std::string id_argument(const Args& args, const std::string& command) {
  if (args.positionals.size() > 1) {
    throw JrError(command + " takes one ID", ExitCode::invalid);
  }
  if (args.positionals.empty() || args.positionals.front().empty()) {
    throw JrError(command + " needs an ID: jr " + command +
                      " A4K (did your shell eat a #? Leave it out, or put "
                      "quotes around the ID)",
                  ExitCode::invalid);
  }
  return args.positionals.front();
}

Id find_id(const Snapshot& snapshot, const PrefixTable& ids,
           std::string_view text) {
  const std::span<const Id> matches = find_matches(ids, text);
  if (matches.size() != 1) {
    throw no_single_match(snapshot, ids, text);
  }
  return matches.front();
}

JrError no_single_match(const Snapshot& snapshot, const PrefixTable& ids,
                        std::string_view text) {
  const std::string quoted = '"' + std::string(text) + '"';
  const std::span<const Id> matches = find_matches(ids, text);
  if (matches.empty()) {
    return {"no item has an ID that starts with " + quoted,
            ExitCode::not_found};
  }
  std::string message = quoted + " can be any of these:";
  for (const Id& id : matches) {
    message += "\n  " + item_line(snapshot, ids, id);
  }
  return {message, ExitCode::ambiguous_id};
}

std::vector<Id> find_ids(const Snapshot& snapshot, const PrefixTable& ids,
                         const std::vector<std::string>& texts) {
  std::vector<Id> result;
  for (const std::string& text : texts) {
    const Id id = find_id(snapshot, ids, text);
    if (std::ranges::find(result, id) == result.end()) {
      result.push_back(id);
    }
  }
  return result;
}

std::string item_line(const Snapshot& snapshot, const PrefixTable& ids,
                      const Id& id) {
  if (const Item* const item = snapshot.find(id)) {
    return ids.handle(id) + ' ' + std::string(status_word(item->status)) + ' ' +
           item->summary.value_or(item->title);
  }
  if (snapshot.is_unreadable(id)) {
    return ids.handle(id) + " unreadable";
  }
  // In full: a handle is only good for looking up what's in the store.
  return std::string(id.text()) + " missing";
}

} // namespace jumpring
