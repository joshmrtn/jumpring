#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/comment_value.hpp"
#include "cli/date_value.hpp"
#include "cli/file_values.hpp"
#include "cli/findings.hpp"
#include "cli/item_lines.hpp"
#include "cli/item_mentions.hpp"
#include "cli/long_text.hpp"
#include "cli/one_line.hpp"
#include "cli/open_store.hpp"
#include "cli/priority_value.hpp"
#include "cli/project_names.hpp"
#include "cli/run.hpp"
#include "cli/session.hpp"
#include "core/error.hpp"
#include "core/file_path.hpp"
#include "core/finding.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/org.hpp"
#include "core/prefix_table.hpp"
#include "core/registry.hpp"
#include "core/snapshot.hpp"
#include "core/timestamp.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"
#include "store/path_cache.hpp"
#include "store/registry.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

namespace {

constexpr std::array edit_flags = {
    FlagSpec{.name = "-t", .kind = FlagKind::value},
    FlagSpec{.name = "-s", .kind = FlagKind::value},
    FlagSpec{.name = "-d", .kind = FlagKind::value},
    FlagSpec{.name = "-c", .kind = FlagKind::value},
    FlagSpec{.name = "-p", .kind = FlagKind::value},
    FlagSpec{.name = "--sched", .kind = FlagKind::value},
    FlagSpec{.name = "--due", .kind = FlagKind::value},
    FlagSpec{.name = "--needs", .kind = FlagKind::list},
    FlagSpec{.name = "--file", .kind = FlagKind::list},
    FlagSpec{.name = "--proj", .kind = FlagKind::list},
    FlagSpec{.name = "--global", .kind = FlagKind::toggle},
    FlagSpec{.name = "--note", .kind = FlagKind::toggle},
    FlagSpec{.name = "--todo", .kind = FlagKind::toggle},
};

[[noreturn]] void refuse(const std::string& message) {
  throw JrError(message, ExitCode::invalid);
}

// As a flag's value, this clears what the item has.
constexpr std::string_view none = "none";

void check_flags(const Args& args) {
  if (args.flags.empty()) {
    refuse("edit needs a flag that says what to change, such as -p 1; "
           "jr edit --help lists them");
  }
  if (args.has("--note") && args.has("--todo")) {
    refuse("--note and --todo can't be used together");
  }
  if (args.value("-d") == "-" && args.value("-c") == "-") {
    refuse("only one of -d and -c can read stdin");
  }
}

// The new description: null without -d, and empty for -d none.
std::optional<std::string> description(const Invocation& invocation,
                                       const Args& args) {
  const std::optional<std::string> text = args.value("-d");
  if (!text) {
    return std::nullopt;
  }
  return *text == none ? "" : long_text(invocation, *text, "the description");
}

// The delay that org keeps when a date changes. It drops one after a repeater
// like .+1d/3d, and --3d after any repeater.
std::optional<Delay> kept_delay(const Timestamp& old) {
  const bool dropped =
      old.repeater && old.delay &&
      (old.repeater->at_most.has_value() || old.delay->first_only);
  return dropped ? std::nullopt : old.delay;
}

// Changes `date` to what `flag` says, if it was given. As in org, a new date
// keeps the repeater and most delays of the old one, but not its time of day.
void set_date(std::optional<Timestamp>& date, const Invocation& invocation,
              const Args& args, const std::string& flag) {
  const std::optional<std::string> text = args.value(flag);
  if (!text) {
    return;
  }
  if (*text == none) {
    date.reset();
    return;
  }
  Timestamp changed = {.date = date_value(*text, invocation.today, flag)};
  if (date) {
    changed.repeater = date->repeater;
    changed.delay = kept_delay(*date);
  }
  date = changed;
}

// `handle` is the item's ID in the message.
void set_kind(Item& item, const Args& args, const std::string& handle) {
  if (args.has("--note")) {
    if (item.kind == Kind::todo && item.status == Status::done) {
      refuse(handle + " is done, and a note can't be; first run: jr reopen " +
             handle);
    }
    item.kind = Kind::note;
    if (item.status != Status::dropped) {
      item.status = Status::none; // a hand edit can give a note a keyword
      item.closed.reset();
    }
  } else if (args.has("--todo")) {
    item.kind = Kind::todo;
    if (item.status == Status::none) {
      item.status = Status::todo;
    }
  }
}

// What the item needs according to --needs, which must be there.
std::vector<Id> new_needs(const Snapshot& snapshot, const PrefixTable& ids,
                          const Item& old, const Args& args) {
  const std::vector<std::string> texts = args.values("--needs");
  if (std::ranges::find(texts, none) != texts.end()) {
    if (texts.size() > 1) {
      refuse("--needs none means no dependencies, so it can't be used with an "
             "ID");
    }
    return {};
  }
  std::vector<Id> needs = find_ids(snapshot, ids, texts);
  for (const Id& need : needs) {
    // One that's in the store already may be on a cycle: that's no reason to
    // refuse this change.
    if (std::ranges::find(old.needs, need) == old.needs.end()) {
      check_cycle(snapshot, ids, old.id, need);
    }
  }
  return needs;
}

// Refuses names that no project has. The item can stay in one that it's in
// already: jr check reports those.
//
// Also refuses to change the item's only project if it has paths without a
// project's name: they'd point into the other one. `files` are the paths that
// it keeps, so none if the same edit replaces them. That's fine if no project
// has the old name, since it must be a mistake.
void check_new_projects(const StoreLayout& store, const Item& old,
                        const std::vector<std::string>& names,
                        const std::vector<FilePath>& files) {
  if (names == old.projects) {
    return;
  }
  const ParsedRegistry registry = load_registry(store);
  std::vector<std::string> added = names;
  std::erase_if(added, [&](const std::string& name) {
    return std::ranges::find(old.projects, name) != old.projects.end();
  });
  check_known(registry, added);

  // Else validate() reports the paths.
  if (names.size() != 1 || old.projects.size() != 1 ||
      !unknown_names(registry, old.projects).empty()) {
    return;
  }
  const auto file =
      std::ranges::find(files, FilePath::Kind::repo_relative, &FilePath::kind);
  if (file != files.end()) {
    const std::string& project = old.projects.front();
    const FilePath named = {.kind = FilePath::Kind::project,
                            .project = project,
                            .path = file->path};
    refuse(file->text() + " is in project " + project +
           ", but would then point into " + names.front() +
           "; first change it to " + named.text() + " in the item's file");
  }
}

// The values to clear even if they can't be read.
Clear cleared(const Args& args) {
  return {.scheduled = args.value("--sched") == none,
          .deadline = args.value("--due") == none,
          .needs = args.values("--needs") == std::vector{std::string(none)},
          .files = args.values("--file") == std::vector{std::string(none)}};
}

// If a flag is none, a warning for each value that's still in the item's file
// and can't be read: to jr the item doesn't have those. cleared() has the flags
// that do remove them. `findings` are those of the file as it was saved: if
// this read it again and that failed, the user wouldn't see what was removed.
std::string values_left(const std::vector<Finding>& findings,
                        const Args& args) {
  const bool clears = std::ranges::any_of(args.flags, [](const auto& flag) {
    return std::ranges::find(flag.second, none) != flag.second.end();
  });
  std::string lines;
  if (clears) {
    for (const Finding& finding : findings) {
      if (finding.key.starts_with("bad-value ")) {
        lines += warning_line(finding);
      }
    }
  }
  return lines;
}

Output edit(Context& context, const Args& args) {
  const std::string id_text = id_argument(args, "edit");
  check_flags(args);
  const Invocation& invocation = context.invocation;
  const std::optional<std::vector<std::string>> projects = project_names(args);
  // Before taking the lock, since it may wait for stdin.
  const std::optional<std::string> text = description(invocation, args);
  const std::optional<std::string> comment = comment_value(invocation, args);

  const StoreLayout store = open_store(invocation);
  // Before taking the lock too, since it may run git.
  const std::vector<KnownRepo> repos = args.has("--file")
                                           ? known_repos(invocation, store)
                                           : std::vector<KnownRepo>();
  const WriteLock lock(store.lock);
  const Snapshot before = load_metadata(store, invocation.now).snapshot;
  const PrefixTable ids = before.prefix_table();
  const Id id = find_id(before, ids, id_text);
  const Item old = read_item(store, id);

  Item item = old;
  if (const auto title = args.value("-t")) {
    if (*title == none) {
      refuse("a title can't be cleared; to retire the item: jr drop " +
             ids.handle(id));
    }
    item.title = one_line(*title, "the title");
  }
  if (const auto summary = args.value("-s")) {
    item.summary = *summary == none
                       ? std::nullopt
                       : std::optional(one_line(*summary, "the summary"));
  }
  if (const auto priority = args.value("-p")) {
    item.priority = *priority == none ? std::nullopt : priority_value(args);
  }
  if (text) {
    check_mentions(before, ids, *text, "the description");
    item.description = *text;
  }
  set_date(item.scheduled, invocation, args, "--sched");
  set_date(item.deadline, invocation, args, "--due");
  set_kind(item, args, ids.handle(id));
  if (args.has("--needs")) {
    item.needs = new_needs(before, ids, old, args);
  }
  if (projects) {
    check_new_projects(store, old, *projects,
                       args.has("--file") ? std::vector<FilePath>()
                                          : old.files);
    item.projects = *projects;
  }
  if (args.has("--file")) {
    item.files = file_values(args, invocation.home);
  }

  if (comment) {
    check_mentions(before, ids, *comment, "the comment");
    add_comment(item, invocation, *comment);
  }

  // Without a new text or another change, nothing is written, so that "already
  // like that" is true.
  std::string messages =
      text || item != old ? expand_item_mentions(before, ids, item) : "";

  const Snapshot after = before.with(item);
  messages += check_change(before, after, id);
  if (args.has("--file") && !item.files.empty()) {
    messages += check_files(item, &old,
                            {.registry = load_registry(store),
                             .repos = repos,
                             .home = invocation.home});
  }
  // Even if the item is the same: a value to clear may be one that jr can't
  // read, so that the item doesn't have it.
  const SavedItem saved = save_item(store, old, item, lock, cleared(args));
  note_change(invocation, store, id, saved);
  messages += removed_lines(saved.removed);
  if (item == old && saved.removed.empty()) {
    messages += ids.handle(id) + " is already like that\n";
  }
  return {.out = item_line(after, ids, id) + "\n",
          .err = messages + values_left(saved.findings, args)};
}

constexpr std::string_view edit_usage =
    R"(jr edit ID [-t TITLE] [-s SUMMARY] [-d TEXT|-] [--sched DATE] [--due DATE]
           [-p 1-3] [--needs ID]... [--file PATH]... [--proj NAME]...
           [--global] [--note|--todo] [-c COMMENT]
    Change what the flags name. The word none clears a value: --due none.
)";

constexpr std::string_view edit_details =
    R"(Flags:
    -t TITLE      the title
    -s SUMMARY    one line on what it's about, or none
    -d TEXT       the whole description, or none; -d - reads it from stdin.
                  The old one is gone, but comments stay. #A4K in it mentions
                  that item.
    -c TEXT       also add a comment, like jr comment; -c - reads it from stdin
    --sched DATE  the day to start, or none
    --due DATE    the deadline, or none
    -p 1-3        priority: 1 is the most urgent; or none, which counts as 2
    --needs ID    all it needs, instead of what it needed before, or none.
                  Repeat it for several. To add or remove one, use jr dep.
    --file PATH   the files and directories it's attached to, instead of those
                  before, or none. Repeat it for several.
    --proj NAME   the project it's in, instead of those before. Repeat it for
                  several. The project must exist: jr add makes new ones.
    --global      put it in no project, like --proj none
    --note        make it a note: something to know, not to do
    --todo        make it a TODO again

DATE is a day such as 2027-01-04, or counted from today: +3d, +2w, +1m, +1y.
If the old date repeats, the new one does too.

PATH starts at the top of the item's repo, such as src/auth/, wherever you are
in it. For another project's repo it's NAME:path, and ~/path is in your home
directory. It must exist: for a new file, name the directory it will be in.

If a date, an ID or a path in the file can't be read, none removes that too,
and says what it was. Text after a date is kept.

Examples:
    jr edit A4K -p 1 --due +1w
    jr edit A4K -t "Fix the login page" -s none
    git log -5 | jr edit A4K -d -
)";

} // namespace

Command edit_command() {
  return {.name = "edit",
          .flags = edit_flags,
          .handler = edit,
          .usage = edit_usage,
          .details = edit_details};
}

} // namespace jumpring
