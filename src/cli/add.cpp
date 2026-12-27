#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/date_value.hpp"
#include "cli/findings.hpp"
#include "cli/item_lines.hpp"
#include "cli/long_text.hpp"
#include "cli/open_store.hpp"
#include "cli/priority_value.hpp"
#include "cli/project_names.hpp"
#include "cli/run.hpp"
#include "core/error.hpp"
#include "core/finding.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/org_lines.hpp"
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
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

constexpr std::array add_flags = {
    FlagSpec{.name = "-s", .kind = FlagKind::value},
    FlagSpec{.name = "-d", .kind = FlagKind::value},
    FlagSpec{.name = "-p", .kind = FlagKind::value},
    FlagSpec{.name = "--sched", .kind = FlagKind::value},
    FlagSpec{.name = "--due", .kind = FlagKind::value},
    FlagSpec{.name = "--needs", .kind = FlagKind::list},
    FlagSpec{.name = "--proj", .kind = FlagKind::list},
    FlagSpec{.name = "--note", .kind = FlagKind::toggle},
    FlagSpec{.name = "--global", .kind = FlagKind::toggle},
};

[[noreturn]] void refuse(const std::string& message) {
  throw JrError(message, ExitCode::invalid);
}

// `text` without blanks around it. Refuses what can't go on one line of the
// item's file. `what` names it in the message.
std::string one_line(std::string_view text, const std::string& what) {
  text = trim(text);
  if (text.empty()) {
    refuse(what + " is empty");
  }
  if (text.find_first_of("\r\n") != std::string_view::npos) {
    refuse(what + " must be one line");
  }
  return std::string(text);
}

std::string title(const Args& args) {
  if (args.positionals.empty()) {
    refuse("add needs a title: jr add \"Fix the login page\"");
  }
  if (args.positionals.size() > 1) {
    refuse("add takes one title; put quotes around it if it has spaces");
  }
  return one_line(args.positionals.front(), "the title");
}

std::optional<std::string> summary(const Args& args) {
  const std::optional<std::string> text = args.value("-s");
  return text ? std::optional(one_line(*text, "the summary")) : std::nullopt;
}

// Empty without -d.
std::string description(const Invocation& invocation, const Args& args) {
  const std::optional<std::string> text = args.value("-d");
  return text ? long_text(invocation, *text, "the description") : "";
}

// The date that `flag` gives, as an org timestamp.
std::optional<Timestamp> date(const Invocation& invocation, const Args& args,
                              const std::string& flag) {
  const std::optional<std::string> text = args.value(flag);
  if (!text) {
    return std::nullopt;
  }
  return Timestamp{.date = date_value(*text, invocation.today, flag)};
}

// The items that --needs names, each one once.
std::vector<Id> needs(const Snapshot& snapshot, const PrefixTable& ids,
                      const Args& args) {
  std::vector<Id> result;
  for (const std::string& text : args.values("--needs")) {
    const Id id = find_id(snapshot, ids, text);
    if (std::ranges::find(result, id) == result.end()) {
      result.push_back(id);
    }
  }
  return result;
}

// Who runs jr, if JR_AUTHOR says so.
std::optional<std::string> author(const Invocation& invocation) {
  const auto name = invocation.env.find("JR_AUTHOR");
  if (name == invocation.env.end() || trim(name->second).empty()) {
    return std::nullopt;
  }
  return one_line(name->second, "JR_AUTHOR");
}

Item new_item(const Id& id, const Invocation& invocation, const Args& args,
              std::string description) {
  const bool note = args.has("--note");
  return {
      .id = id,
      .title = title(args),
      .status = note ? Status::none : Status::todo,
      .kind = note ? Kind::note : Kind::todo,
      .priority = priority_value(args),
      .scheduled = date(invocation, args, "--sched"),
      .deadline = date(invocation, args, "--due"),
      .created = Timestamp{.date = invocation.today,
                           .time = invocation.time,
                           .active = false},
      .author = author(invocation),
      .summary = summary(args),
      .description = std::move(description),
  };
}

Output add(Context& context, const Args& args) {
  const Invocation& invocation = context.invocation;
  std::optional<std::vector<std::string>> projects = project_names(args);

  // Before taking the lock: it may wait for stdin, and others shouldn't have to
  // wait for that too.
  std::string text = description(invocation, args);

  const StoreLayout store = open_store(invocation);
  // Before taking the lock, since it runs git.
  std::optional<CurrentRepo> repo;
  if (!projects || !unknown_names(load_registry(store), *projects).empty()) {
    repo = current_repo(invocation, store);
  }

  // Taken before loading, so that no other jr can add the same ID in between.
  const WriteLock lock(store.lock);
  // Loaded again: another jr may just have registered this repo.
  const ParsedRegistry registry = load_registry(store);
  const bool by_default = !projects;
  if (by_default) {
    projects = default_projects(registry, repo);
  }
  const std::optional<Project> project = new_project(registry, *projects, repo);
  const std::vector<std::string> roots =
      repo ? repo->roots.value_or(std::vector<std::string>())
           : std::vector<std::string>();
  // The project is known, but not by the root commits that the repo has now.
  const bool new_roots =
      by_default && !project && repo && has_unknown_roots(registry, *repo);
  const Snapshot snapshot = load_metadata(store, invocation.now).snapshot;
  const PrefixTable ids = snapshot.prefix_table();

  std::mt19937_64 rng(invocation.seed);
  const Id id = Id::generate(rng, ids.ids());
  Item item = new_item(id, invocation, args, std::move(text));
  item.needs = needs(snapshot, ids, args);
  item.projects = std::move(*projects);

  const std::string warnings = check_change(snapshot, snapshot.with(item), id);
  if (project || (repo && new_roots)) {
    // The project goes first, so that no item is ever in an unknown one. If the
    // item can't be saved, the project shouldn't be either.
    check_new_item(item);
    if (project) {
      save_new_project(store, *project, lock);
      context.notices +=
          "registered this repo as project " + project->name + "\n";
    } else {
      const std::string& name = item.projects.front();
      save_roots(store, name, roots, lock);
      context.notices += changed_root_line(invocation, *repo, name);
    }
    for (const Finding& finding : registry.findings) {
      context.notices += warning_line(finding);
    }
  }
  save_new_item(store, item, lock);
  // Not if --proj named a project that another jr added in the meantime: this
  // repo may not be in it, and its last roots would be lost.
  if (repo && (by_default || project)) {
    remember_repo(store, {.path = repo->path, .roots = roots});
  }
  return {.out = ids.handle(id) + "\n", .err = warnings};
}

constexpr std::string_view add_usage =
    R"(jr add TITLE [-s SUMMARY] [-d TEXT|-] [-p 1-3] [--sched DATE] [--due DATE]
             [--needs ID]... [--proj NAME]... [--global] [--note]
    Save a TODO, or a note with --note, and print its ID.
)";

constexpr std::string_view add_details =
    R"(Flags:
    -s SUMMARY    one line on what it's about; lists show it next to the title
    -d TEXT       the description, of any length; -d - reads it from stdin
    -p 1-3        priority: 1 is the most urgent, and none counts as 2
    --sched DATE  the day to start: jr ready leaves it out until then
    --due DATE    the deadline
    --needs ID    blocked until that item is done or dropped; not for notes.
                  Repeat it for several.
    --proj NAME   put it in this project, not the current repo's. Repeat it for
                  several. A new name registers the current repo under it.
    --global      put it in no project
    --note        save a note: something to know, not to do

DATE is a day such as 2027-01-04, or counted from today: +3d, +2w, +1m, +1y.
The first item in a repo registers it as a project, named after its folder.

Examples:
    jr add "Fix the login page" -p 1 -s "Session cookie expires too early"
    jr add "Write release notes" --needs A48 --due +2w
    git log -5 | jr add "Recent changes" --note -d -
)";

} // namespace

Command add_command() {
  return {.name = "add",
          .flags = add_flags,
          .handler = add,
          .usage = add_usage,
          .details = add_details};
}

} // namespace jumpring
