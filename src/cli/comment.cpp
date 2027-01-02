#include "cli/args.hpp"
#include "cli/author.hpp"
#include "cli/commands.hpp"
#include "cli/item_lines.hpp"
#include "cli/item_mentions.hpp"
#include "cli/long_text.hpp"
#include "cli/open_store.hpp"
#include "cli/run.hpp"
#include "cli/session.hpp"
#include "core/error.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"
#include "core/timestamp.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

namespace {

constexpr std::array comment_flags = {
    FlagSpec{.name = "-d", .kind = FlagKind::value},
};

[[noreturn]] void refuse(const std::string& message) {
  throw JrError(message, ExitCode::invalid);
}

// The arguments, as they were typed.
struct Request {
  std::string id;
  std::string text; // "-" for stdin
};

Request read_request(const Args& args) {
  std::vector<std::string> texts = args.positionals;
  Args id;
  if (!texts.empty()) {
    id.positionals.push_back(texts.front());
    texts.erase(texts.begin());
  }
  const std::string id_text = id_argument(id, "comment");

  if (texts.size() > 1) {
    refuse("comment takes one text; put quotes around it if it has spaces");
  }
  const std::optional<std::string> flag = args.value("-d");
  if (flag && !texts.empty()) {
    refuse("comment takes one text, so it can't be used with -d too");
  }
  if (!flag && texts.empty()) {
    refuse("comment needs a text: jr comment A4K \"Did the first half\", or "
           "-d - to read it from stdin");
  }
  return {.id = id_text, .text = flag ? *flag : texts.front()};
}

Output comment(Context& context, const Args& args) {
  const Request request = read_request(args);
  const Invocation& invocation = context.invocation;
  // Before taking the lock, since it may wait for stdin.
  const std::string text = long_text(invocation, request.text, "the comment");

  const StoreLayout store = open_store(invocation);
  const WriteLock lock(store.lock);
  const Snapshot snapshot = load_metadata(store, invocation.now).snapshot;
  const PrefixTable ids = snapshot.prefix_table();
  const Id id = find_id(snapshot, ids, request.id);
  check_mentions(snapshot, ids, text, "the comment");

  const Item old = read_item(store, id);
  Item item = old;
  item.comments.push_back({.time = {.date = invocation.today,
                                    .time = invocation.time,
                                    .active = false},
                           .author = author(invocation),
                           .body = text});
  const std::string mentions = expand_item_mentions(snapshot, ids, item);
  // No check_change(): a comment can't break a dependency.
  note_change(invocation, store, id, save_item(store, old, item, lock));
  return {.out = item_line(snapshot, ids, id) + "\n", .err = mentions};
}

constexpr std::string_view comment_usage =
    R"(jr comment ID TEXT|-d TEXT|-d -
    Add a comment to an item, such as what you did and what's next.
)";

constexpr std::string_view comment_details =
    R"(Flags:
    -d TEXT       the comment, of any length, like TEXT without the flag. For
                  both, - reads it from stdin. #A4K in it mentions that item.

Comments go below the description, each with the time, and with the author if
JR_AUTHOR is set. jr show prints them. Finished items can have new ones too.

Examples:
    jr comment A4K "Login works; next: the logout button"
    git log -5 | jr comment A4K -d -
)";

} // namespace

Command comment_command() {
  return {.name = "comment",
          .flags = comment_flags,
          .handler = comment,
          .usage = comment_usage,
          .details = comment_details};
}

} // namespace jumpring
