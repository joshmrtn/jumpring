#include "cli/args.hpp"
#include "cli/author.hpp"
#include "cli/commands.hpp"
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
#include "core/finding.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/prefix_table.hpp"
#include "core/registry.hpp"
#include "core/snapshot.hpp"
#include "core/timestamp.hpp"
#include "platform/platform.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"
#include "store/path_cache.hpp"
#include "store/registry.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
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
    FlagSpec{.name = "--file", .kind = FlagKind::list},
    FlagSpec{.name = "--proj", .kind = FlagKind::list},
    FlagSpec{.name = "--note", .kind = FlagKind::toggle},
    FlagSpec{.name = "--global", .kind = FlagKind::toggle},
};

[[noreturn]] void refuse(const std::string& message) {
  throw JrError(message, ExitCode::invalid);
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

// Puts `repo` in `repos`, instead of what was known about its path.
void update_repo(std::vector<KnownRepo>& repos, const KnownRepo& repo) {
  std::erase_if(repos, [&](const KnownRepo& other) {
    return same_path(other.path, repo.path);
  });
  repos.push_back(repo);
}

// The path as an argument that bash and PowerShell both take as it is. It can't
// have a single quote in it.
std::string shell_argument(const std::string& path) {
  const bool plain = std::ranges::all_of(path, [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '/' || c == '.' || c == '_' ||
           c == '-';
  });
  return plain ? path : "'" + path + "'";
}

// Says how to attach the item to the files that its text names, if any: an item
// with files comes up when someone works on them. Only a hint, since naming a
// file isn't the same as being about it.
std::string attach_hint(const Item& item, const std::string& handle,
                        const std::filesystem::path& repo) {
  constexpr std::size_t max_files = 3; // more is probably a list of examples
  std::vector<std::string> files = named_files(
      item.title + "\n" + item.summary.value_or("") + "\n" + item.description,
      repo);
  // The shells have no common way to write those.
  std::erase_if(files, [](const std::string& file) {
    return file.find('\'') != file.npos;
  });
  if (files.empty()) {
    return "";
  }
  files.resize(std::min(files.size(), max_files));
  std::string names;
  std::string flags;
  for (const std::string& file : files) {
    names += (names.empty() ? "" : ", ") + file;
    flags += " --file " + shell_argument(file);
  }
  return "names " + names + "; if it's about " +
         (files.size() == 1 ? "that" : "those") + ": jr edit " + handle +
         flags + "\n";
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
  std::vector<KnownRepo> repos;
  if (args.has("--file")) {
    // current_repo() has run git already, and that's newer than the cache.
    repos = repo ? load_path_cache(store) : known_repos(invocation, store);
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
  check_mentions(snapshot, ids, text, "the description");

  std::mt19937_64 rng(invocation.seed);
  const Id id = Id::generate(rng, ids.ids());
  Item item = new_item(id, invocation, args, std::move(text));
  item.needs = find_ids(snapshot, ids, args.values("--needs"));
  item.projects = std::move(*projects);
  item.files = file_values(args, invocation.home);
  const std::string mentions = expand_item_mentions(snapshot, ids, item);

  std::string warnings = check_change(snapshot, snapshot.with(item), id);
  if (!item.files.empty()) {
    // As they will be after this command.
    ParsedRegistry places = registry;
    if (project) {
      places.projects.push_back(*project);
    } else if (new_roots) {
      std::vector<std::string>& known =
          std::ranges::find(places.projects, item.projects.front(),
                            &Project::name)
              ->roots;
      known.insert(known.end(), roots.begin(), roots.end());
    }
    if (repo) {
      update_repo(repos, {.path = repo->path, .roots = roots});
    }
    warnings += check_files(item, nullptr,
                            {.registry = std::move(places),
                             .repos = std::move(repos),
                             .home = invocation.home});
  }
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
  const std::uint64_t hash = save_new_item(store, item, lock);
  note_seen(invocation, store, id, hash);
  // Not if --proj named a project that another jr added in the meantime: this
  // repo may not be in it, and its last roots would be lost.
  if (repo && (by_default || project)) {
    remember_repo(store, {.path = repo->path, .roots = roots});
  }
  if (repo && by_default && !args.has("--file")) {
    warnings += attach_hint(item, ids.handle(id), repo->path);
  }
  return {.out = ids.handle(id) + "\n", .err = mentions + warnings};
}

constexpr std::string_view add_usage =
    R"(jr add TITLE [-s SUMMARY] [-d TEXT|-] [-p 1-3] [--sched DATE] [--due DATE]
           [--needs ID]... [--file PATH]... [--proj NAME]... [--global] [--note]
    Save a TODO (or --note) and print its ID. Attach the files it's about.
)";

constexpr std::string_view add_details =
    R"(Flags:
    -s SUMMARY    one line on what it's about; lists show it next to the title
    -d TEXT       the description, of any length; -d - reads it from stdin.
                  #A4K in it mentions that item.
    -p 1-3        priority: 1 is the most urgent, and none counts as 2
    --sched DATE  the day to start: jr ready leaves it out until then
    --due DATE    the deadline
    --needs ID    blocked until that item is done or dropped; not for notes.
                  Repeat it for several.
    --file PATH   attach it to a file, or to a directory and all that's in it.
                  Repeat it for several.
    --proj NAME   put it in this project, not the current repo's. Repeat it for
                  several. A new name registers the current repo under it.
    --global      put it in no project
    --note        save a note: something to know, not to do

DATE is a day such as 2027-01-04, or counted from today: +3d, +2w, +1m, +1y.
PATH starts at the top of the item's repo, such as src/auth/, wherever you are
in it. For another project's repo it's NAME:path, and ~/path is in your home
directory. It must exist: for a new file, name the directory it will be in.

The first item in a repo registers it as a project, named after its folder.

Examples:
    jr add "Fix the login page" -p 1 -s "Session cookie expires too early"
    jr add "Write release notes" --needs A4K --due +2w
    jr add "Tokens are cached for an hour" --note --file src/auth/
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
