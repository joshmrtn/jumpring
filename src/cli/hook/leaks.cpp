#include "cli/hook/leaks.hpp"

#include "cli/hook/command_files.hpp"
#include "cli/hook/translator.hpp"
#include "cli/leak_report.hpp"
#include "cli/open_store.hpp"
#include "cli/run.hpp"
#include "core/id.hpp"
#include "core/mentions.hpp"
#include "core/org_lines.hpp"
#include "core/prefix_table.hpp"
#include "core/registry.hpp"
#include "core/snapshot.hpp"
#include "platform/platform.hpp"
#include "store/fs.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "store/registry.hpp"
#include "store/repo.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

// Whether `path` is `dir` or somewhere in it. `path` doesn't have to exist.
// Asks the system if two directories are the same one, since a path can be
// spelled in several ways, such as in another case on Windows.
bool is_inside(std::filesystem::path path, const std::filesystem::path& dir) {
  while (true) {
    std::error_code error; // if `path` doesn't exist: then it isn't `dir`
    if (std::filesystem::equivalent(path, dir, error)) {
      return true;
    }
    std::filesystem::path parent = path.parent_path();
    if (parent == path) { // the root is its own parent
      return false;
    }
    path = std::move(parent);
  }
}

// Whether this repo may name items. Not if it's in a project that isn't private
// too: forks share their root commits, so this could be the public one.
bool is_private(const Invocation& there, const StoreLayout& store,
                const std::filesystem::path& repo) {
  const std::vector<Project> projects = load_registry(store).projects;
  // Most stores have none, and then there's no need to run git.
  if (std::ranges::none_of(projects, &Project::is_private)) {
    return false;
  }
  std::optional<std::vector<std::string>> roots;
  try {
    // Not from the path cache: another repo could be at this path by now.
    roots = there.root_commits(repo);
  } catch (const std::runtime_error&) { // JrError or std::system_error
    // A leak was found, so don't let it through without knowing.
    return false;
  }
  if (!roots) {
    return false;
  }
  bool found = false;
  for (const Project& project : projects) {
    if (std::ranges::find_first_of(project.roots, *roots) !=
        project.roots.end()) {
      if (!project.is_private) {
        return false;
      }
      found = true;
    }
  }
  return found;
}

struct Change {
  std::string before;
  std::string after;
};

// What the write does to the whole file, since an edit can complete an ID with
// the text next to it: B7Q instead of A4K in "see #A4K". If the old text isn't
// in the file as it was given, such as with other line endings, only the part
// that the harness sent.
Change find_change(const HookEvent& event, const std::filesystem::path& path) {
  std::string file = read_if_exists(path);
  if (!event.old_text) {
    return {.before = std::move(file), .after = event.text};
  }
  const std::string& old_text = *event.old_text;
  if (old_text.empty() || file.find(old_text) == std::string::npos) {
    return {.before = old_text, .after = event.text};
  }
  // Everywhere: an editing tool refuses a text that's there more than once,
  // unless it was asked to replace them all.
  std::string after;
  std::size_t start = 0;
  std::size_t next = file.find(old_text);
  while (next != std::string::npos) {
    after.append(file, start, next - start).append(event.text);
    start = next + old_text.size();
    next = file.find(old_text, start);
  }
  after.append(file, start);
  return {.before = std::move(file), .after = std::move(after)};
}

// The leaks in `text` of each item that `old_text` names less often. All of
// that item's, since nothing tells which one is new.
std::vector<Leak> added_leaks(std::string_view text, std::string_view old_text,
                              const PrefixTable& ids) {
  // What a leak can stand for is a part of the one table in `ids`, so where it
  // starts and its size tell it apart from others.
  using Key = std::pair<const Id*, std::size_t>;
  const auto key = [](const Leak& leak) {
    return Key(leak.items.data(), leak.items.size());
  };
  std::vector<Leak> leaks = find_leaks(text, ids);
  std::map<Key, std::ptrdiff_t> added;
  for (const Leak& leak : leaks) {
    ++added[key(leak)];
  }
  for (const Leak& leak : find_leaks(old_text, ids)) {
    --added[key(leak)];
  }
  std::erase_if(leaks,
                [&](const Leak& leak) { return added.at(key(leak)) <= 0; });
  return leaks;
}

enum class Audience {
  none,   // the command shows nothing to others, as far as jr can tell
  repo,   // whoever can read the repo that it's run in
  anyone, // maybe another repo, so it doesn't matter where it's run
};

// Who gets to see what's in this shell command. Goes by the words in it: git
// and then commit or tag, or gh. They don't have to be a command, as in
// echo gh, but that only matters if there's a leak too.
Audience find_audience(std::string_view command) {
  // What programs' and subcommands' names are made of. Not / or a dot, so that
  // /usr/bin/gh and gh.exe have gh as a word.
  constexpr std::string_view word_characters =
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_";
  Audience audience = Audience::none;
  bool after_git = false;
  std::size_t begin = command.find_first_of(word_characters);
  while (begin != std::string_view::npos) {
    const std::size_t end = std::min(
        command.find_first_not_of(word_characters, begin), command.size());
    const std::string_view word = command.substr(begin, end - begin);
    // Windows finds GH too.
    if (equal_ignoring_case(word, "gh")) {
      return Audience::anyone;
    }
    if (equal_ignoring_case(word, "git")) {
      after_git = true;
    } else if (after_git && (word == "commit" || word == "tag")) {
      audience = Audience::repo;
    }
    begin = command.find_first_of(word_characters, end);
  }
  return audience;
}

// The leaks in the text files that the command names, for the agent. Empty if
// there are none.
std::string report_files(const Invocation& there, std::string_view command,
                         const Snapshot& snapshot, const PrefixTable& ids) {
  // Far more than GitHub takes for a text. Not a program for a release.
  constexpr std::uintmax_t max_size = std::uintmax_t{4} * 1024 * 1024;
  std::string report;
  for (const CommandFile& file : find_command_files(there, command)) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(file.path, error);
    if (error || size > max_size) {
      continue;
    }
    std::string text;
    try {
      text = read_file(file.path);
    } catch (const std::system_error&) {
      // The command most likely can't read it either. Failing here would let
      // everything through, with the leaks that were found.
      continue;
    }
    if (text.find('\0') != std::string::npos) { // not text, as git sees it
      continue;
    }
    if (const std::vector<Leak> leaks = find_leaks(text, ids); !leaks.empty()) {
      report += leak_report(file.name, text, leaks, snapshot, ids);
    }
  }
  if (!report.empty()) {
    report +=
        "jr reads a file as it is before the command runs. To repair one, "
        "change it in a command of its own, and then post it\n";
  }
  return report;
}

} // namespace

HookAnswer check_write(const Invocation& there, const HookEvent& event) {
  const std::filesystem::path path = there.cwd / utf8_path(event.path);
  const std::optional<std::filesystem::path> repo = find_repo(path);
  if (!repo) {
    return {};
  }
  const StoreLayout store = open_store(there);
  if (is_inside(path, store.projects.parent_path())) {
    return {};
  }
  const Snapshot snapshot = load_metadata(store, there.now).snapshot;
  const PrefixTable ids = snapshot.prefix_table();
  const Change change = find_change(event, path);
  const std::vector<Leak> leaks = added_leaks(change.after, change.before, ids);
  if (leaks.empty() || is_private(there, store, *repo)) {
    return {};
  }
  return {.kind = HookAnswer::Kind::deny,
          .text = "jr stopped this write: others can read what's in a repo, "
                  "and the new text names private items\n" +
                  leak_report("", change.after, leaks, snapshot, ids)};
}

HookAnswer check_command(const Invocation& there, const HookEvent& event) {
  const Audience audience = find_audience(event.command);
  if (audience == Audience::none) {
    return {};
  }
  std::optional<std::filesystem::path> repo; // if only its readers matter
  if (audience == Audience::repo) {
    repo = find_repo(there.cwd);
    if (!repo) {
      return {};
    }
  }
  const StoreLayout store = open_store(there);
  if (repo && is_inside(there.cwd, store.projects.parent_path())) {
    return {};
  }
  const Snapshot snapshot = load_metadata(store, there.now).snapshot;
  const PrefixTable ids = snapshot.prefix_table();
  std::string report;
  if (const std::vector<Leak> leaks = find_leaks(event.command, ids);
      !leaks.empty()) {
    report = leak_report("", event.command, leaks, snapshot, ids);
  }
  if (audience == Audience::anyone) {
    report += report_files(there, event.command, snapshot, ids);
  }
  if (report.empty() || (repo && is_private(there, store, *repo))) {
    return {};
  }
  return {.kind = HookAnswer::Kind::deny,
          .text = "jr stopped this command: others can read what it commits or "
                  "posts, and it names private items. If a name is only there "
                  "for jr, run that part on its own\n" +
                  report};
}

} // namespace jumpring
