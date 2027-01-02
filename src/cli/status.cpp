#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/comment_value.hpp"
#include "cli/findings.hpp"
#include "cli/item_lines.hpp"
#include "cli/item_mentions.hpp"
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

// jr done, jr drop and jr reopen.
namespace jumpring {

namespace {

constexpr std::array status_flags = {
    FlagSpec{.name = "-c", .kind = FlagKind::value},
};

std::string_view status_name(Status status) {
  switch (status) {
  case Status::none:
  case Status::todo:
    return "open";
  case Status::done:
    return "done";
  case Status::dropped:
    return "dropped";
  }
  return "";
}

// `item` with another status. As in org, CLOSED is when it stopped being open:
// going from done to dropped, or back, doesn't change it.
Item with_status(Item item, Status status, const Invocation& invocation) {
  const bool was_open = is_open(item);
  item.status = status;
  if (is_open(item)) {
    item.closed.reset();
  } else if (was_open) {
    item.closed = Timestamp{
        .date = invocation.today, .time = invocation.time, .active = false};
  }
  return item;
}

// Refuses to mark `item` as done if it never can be. `handle` is its ID in the
// message.
void check_can_be_done(const Item& item, const std::string& handle) {
  if (item.kind == Kind::note) {
    throw JrError(handle +
                      " is a note, so it can't be done; to retire it: "
                      "jr drop " +
                      handle,
                  ExitCode::invalid);
  }
  if (repeats(item)) {
    throw JrError(handle +
                      " repeats, and jr can't move its date yet; mark it as "
                      "done in Emacs, or stop it for good: jr drop " +
                      handle,
                  ExitCode::invalid);
  }
}

// What the three commands share. `command` is the name of the one that runs.
// Status::todo reopens an item: a note then has no status.
Output set_status(Context& context, const Args& args,
                  const std::string& command, Status status) {
  const std::string text = id_argument(args, command);
  const Invocation& invocation = context.invocation;
  // Before taking the lock, since it may wait for stdin.
  const std::optional<std::string> comment = comment_value(invocation, args);
  const StoreLayout store = open_store(invocation);
  const WriteLock lock(store.lock);
  const Snapshot before = load_metadata(store, invocation.now).snapshot;
  const PrefixTable ids = before.prefix_table();
  const Id id = find_id(before, ids, text);

  const Item old = read_item(store, id);
  if (status == Status::todo && old.kind == Kind::note) {
    status = Status::none;
  }
  std::string already;
  if (old.status == status) {
    already =
        ids.handle(id) + " is already " + std::string(status_name(status));
    if (!comment) {
      return {.out = item_line(before, ids, id) + "\n", .err = already + "\n"};
    }
    already += "; added the comment\n";
  } else if (status == Status::done) {
    check_can_be_done(old, ids.handle(id));
  }

  // Not with_status() for the same status: that would remove a CLOSED date from
  // an open item, when only a comment was asked for.
  Item item = old.status == status ? old : with_status(old, status, invocation);
  if (comment) {
    check_mentions(before, ids, *comment, "the comment");
    add_comment(item, invocation, *comment);
  }
  const std::string mentions = expand_item_mentions(before, ids, item);
  const Snapshot after = before.with(item);
  const std::string warnings = check_change(before, after, id);
  const SavedItem saved = save_item(store, old, item, lock);
  note_change(invocation, store, id, saved);
  return {.out = item_line(after, ids, id) + "\n",
          .err = already + mentions + warnings + removed_lines(saved.removed)};
}

Output done(Context& context, const Args& args) {
  return set_status(context, args, "done", Status::done);
}

Output drop(Context& context, const Args& args) {
  return set_status(context, args, "drop", Status::dropped);
}

Output reopen(Context& context, const Args& args) {
  return set_status(context, args, "reopen", Status::todo);
}

constexpr std::string_view done_usage =
    "jr done ID [-c TEXT]    Mark a TODO as done.\n";

constexpr std::string_view done_details =
    R"(Flags:
    -c TEXT       also add a comment, like jr comment; -c - reads it from stdin

What was waiting only for this item is then ready to work on. The item stays in
the store: jr ls --done lists it, and jr reopen undoes this.

If the item still needs others that are open, it's marked as done anyway, with
a warning. A note can't be done: use jr drop when it no longer holds.
)";

constexpr std::string_view drop_usage =
    "jr drop ID [-c TEXT]    Retire a TODO or note that's no longer wanted.\n";

constexpr std::string_view drop_details =
    R"(Flags:
    -c TEXT       also add a comment, like jr comment; -c - reads it from stdin

This is how to delete an item. It stays in the store, so that other items can
still refer to it: jr ls --dropped lists it, and jr reopen undoes this.

A dropped item no longer blocks others. If open items need it, a warning names
them, since they may have to change too.
)";

constexpr std::string_view reopen_usage =
    "jr reopen ID [-c TEXT]  Undo jr done or jr drop.\n";

constexpr std::string_view reopen_details =
    R"(Flags:
    -c TEXT       also add a comment, like jr comment; -c - reads it from stdin

The item is a TODO again, or a note if it was one. It blocks the open items that
need it, as before.
)";

} // namespace

Command done_command() {
  return {.name = "done",
          .flags = status_flags,
          .handler = done,
          .usage = done_usage,
          .details = done_details};
}

Command drop_command() {
  return {.name = "drop",
          .flags = status_flags,
          .handler = drop,
          .usage = drop_usage,
          .details = drop_details};
}

Command reopen_command() {
  return {.name = "reopen",
          .flags = status_flags,
          .handler = reopen,
          .usage = reopen_usage,
          .details = reopen_details};
}

} // namespace jumpring
