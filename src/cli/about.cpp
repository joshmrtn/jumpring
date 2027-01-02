#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/file_values.hpp"
#include "cli/findings.hpp"
#include "cli/item_list.hpp"
#include "cli/open_store.hpp"
#include "cli/project_names.hpp"
#include "cli/run.hpp"
#include "cli/scope.hpp"
#include "core/error.hpp"
#include "core/file_path.hpp"
#include "core/finding.hpp"
#include "core/item.hpp"
#include "core/item_order.hpp"
#include "core/registry.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "store/registry.hpp"
#include "store/seen.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

constexpr std::array about_flags = {
    FlagSpec{.name = "-n", .kind = FlagKind::value},
    FlagSpec{.name = "--once", .kind = FlagKind::value},
};

std::filesystem::path utf8_path(std::string_view text) {
  // As char8_t, because Windows takes plain char for its old encoding.
  return {std::u8string(text.begin(), text.end())};
}

bool is_slash(char c) { return c == '/' || c == '\\'; }

// The full path `path` without any "." or "..", and without a slash at the end.
std::filesystem::path normal(const std::filesystem::path& path) {
  // Not generic_u8string(), which turns two slashes at the start into one.
  const std::u8string text = path.u8string();
  constexpr std::u8string_view slashes = u8"/\\";
  std::size_t start = 0;
  // \\server\share: lexically_normal() would drop one of the two slashes. Only
  // on Windows, where such a path doesn't count as absolute.
  if (!path.is_absolute() && text.find_first_not_of(slashes) == 2) {
    start = std::min(text.find_first_of(slashes, 2), text.size()); // the server
    start = std::min(text.find_first_of(slashes, start + 1), text.size());
  }
  std::filesystem::path result(text.substr(0, start));
  result += std::filesystem::path(text.substr(start)).lexically_normal();
  return result.has_filename() ? result : result.parent_path();
}

// The full path that `text` names.
std::filesystem::path full_path(const std::string& text,
                                const Invocation& invocation) {
  // Shells replace the ~ themselves, but other programs don't.
  if (const std::optional<FilePath> file = FilePath::parse(text);
      file && file->kind == FilePath::Kind::home) {
    if (invocation.home.empty()) {
      throw JrError("can't find " + text +
                        ": jr doesn't know where your home directory is",
                    ExitCode::failed);
    }
    return normal(invocation.home / utf8_path(file->path));
  }
  const std::filesystem::path path = utf8_path(text);
  // Only on Windows: a path from the top, but without a drive.
  if (path.has_root_directory() && !path.is_absolute() && text.size() > 1) {
    if (is_slash(text[1])) {
      return normal(path); // \\server\share
    }
    // Git Bash writes C:/Users as /c/Users.
    const bool has_drive = ((text[1] >= 'a' && text[1] <= 'z') ||
                            (text[1] >= 'A' && text[1] <= 'Z')) &&
                           (text.size() == 2 || is_slash(text[2]));
    if (has_drive) {
      return normal(utf8_path(text.substr(1, 1) + ":/" + text.substr(2)));
    }
  }
  return normal(invocation.cwd / path);
}

// The repos that `path` is in, the closest first. Several for a submodule, say:
// an item of the outer repo can be attached to it, or to a directory above it.
//
// Not with find_repo(), which stops at the first, and throws if the system
// can't look into a directory. Here, the ones above that still count.
std::vector<std::filesystem::path> repos_around(std::filesystem::path path) {
  std::vector<std::filesystem::path> repos;
  while (true) {
    std::error_code error;
    if (std::filesystem::exists(path / ".git", error)) {
      repos.push_back(path);
    }
    std::filesystem::path parent = path.parent_path();
    if (parent == path) { // the root is its own parent
      return repos;
    }
    path = std::move(parent);
  }
}

// Finds the repos that `path` is in, and their projects. Adds a line to `err`
// if that can't be told. Not if a repo has no project: then nothing is attached
// there.
PathPlace find_place(std::filesystem::path path, const Invocation& invocation,
                     const StoreLayout& store, std::string& err) {
  PathPlace place{
      .path = std::move(path), .home = invocation.home, .repos = {}};
  const std::vector<std::filesystem::path> dirs = repos_around(place.path);
  if (dirs.empty()) {
    return place;
  }
  const ParsedRegistry registry = load_registry(store);
  bool all_known = true;
  for (const std::filesystem::path& dir : dirs) {
    const auto cant_tell = [&](const std::string& why) {
      err += "warning: can't tell which project " +
             shown_path(dir, invocation.home) + " is in: " + why + "\n";
    };
    try {
      const std::optional<std::vector<std::string>> roots =
          repo_roots(invocation, store, dir);
      if (!roots) {
        cant_tell("it's a shallow clone, without its first commits");
        continue;
      }
      std::vector<std::string> projects = projects_with(registry, *roots);
      all_known = all_known && !projects.empty();
      place.repos.push_back({.dir = dir, .projects = std::move(projects)});
    } catch (const std::runtime_error& error) { // JrError or std::system_error
      cant_tell(error.what());
    }
  }
  if (!all_known) { // a project may be on a line that can't be read
    for (const Finding& finding : registry.findings) {
      err += warning_line(finding);
    }
  }
  return place;
}

// Leaves out the items that were shown under `key` before and haven't changed
// since. Returns the first `max_rows` of the others: the ones that write_list()
// prints.
SeenItems keep_unseen(std::vector<const Item*>& items, const ListSource& source,
                      const StoreLayout& store, const std::string& key,
                      std::size_t max_rows) {
  const SeenItems seen = load_seen(store, key);
  const auto hash = [&](const Item& item) {
    return source.loaded.hashes.at(item.id);
  };
  std::erase_if(items, [&](const Item* item) {
    const auto found = seen.find(item->id);
    return found != seen.end() && found->second == hash(*item);
  });
  // In the order of write_list().
  std::ranges::sort(
      items, [](const Item* a, const Item* b) { return goes_above(*a, *b); });
  SeenItems shown;
  for (std::size_t i = 0; i < std::min(items.size(), max_rows); ++i) {
    shown.emplace(items[i]->id, hash(*items[i]));
  }
  return shown;
}

// Adds `shown` to what was shown under `key`.
void add_seen(const StoreLayout& store, const std::string& key,
              const SeenItems& shown,
              std::chrono::system_clock::time_point now) {
  // Loaded again, since another process may have saved some in the meantime.
  SeenItems seen = load_seen(store, key);
  for (const auto& [id, hash] : shown) {
    seen.insert_or_assign(id, hash);
  }
  save_seen(store, key, seen, now);
}

Output about(Context& context, const Args& args) {
  if (args.positionals.size() != 1 || args.positionals.front().empty()) {
    throw JrError("about needs one path, such as jr about src/main.cpp",
                  ExitCode::invalid);
  }
  const std::string& text = args.positionals.front();
  const Invocation& invocation = context.invocation;
  const std::size_t max_rows = row_limit(args);
  const std::optional<std::string> key = args.value("--once");
  if (key && key->empty()) {
    throw JrError("--once needs a key, such as a session's ID",
                  ExitCode::invalid);
  }
  const StoreLayout store = open_store(invocation);

  Scope scope{.every_project = true};
  const PathPlace place =
      find_place(full_path(text, invocation), invocation, store, scope.hint);
  const ListSource source =
      list_source(std::move(scope), load_metadata(store, invocation.now));

  std::vector<const Item*> items; // into the source
  for (const Item& item : source.loaded.snapshot.items()) {
    if (is_open(item) && is_attached(item, place)) {
      items.push_back(&item);
    }
  }
  const bool none_attached = items.empty();
  SeenItems shown;
  if (key) {
    shown = keep_unseen(items, source, store, *key, max_rows);
  }
  const bool none = items.empty();
  Output output =
      write_list(source, std::move(items), max_rows, ListColumns::all);
  if (none) {
    output.out.clear(); // most files have nothing, so don't even say that
  }
  if (key && !shown.empty()) {
    // Not before: if printing fails, nobody has seen them.
    output.after_print = [store, key = *key, shown = std::move(shown),
                          now = invocation.now] {
      add_seen(store, key, shown, now);
    };
  }
  if (none_attached) {
    std::error_code error;
    if (!std::filesystem::exists(place.path, error) && !error) {
      output.err += text + " doesn't exist\n";
    }
  }
  return output;
}

constexpr std::string_view about_usage =
    R"(jr about PATH [-n ROWS] [--once KEY]
    List the open items attached to a file, or to a directory above it.
)";

constexpr std::string_view about_details =
    R"(Flags:
    -n ROWS     how many to show at most; 20 if not given
    --once KEY  leave out what was shown before with the same KEY, unless the
                item has changed since. KEY is any text, such as a session's ID.
                It's forgotten after 30 days without anything new to show.

PATH is a file or directory as you'd give it to any other program: a full path,
or one from the current directory. It can be in another repo than the current
one. Attach items to paths with the --file flag of jr add and jr edit.

Prints nothing if there are no such items. Leaves out done and dropped ones.

Titles and summaries longer than 200 characters are cut off; jr show prints them
in full.

Examples:
    jr about src/auth/login.cpp
    jr about ~/.config/git
    jr about src/auth/login.cpp --once my-session
)";

} // namespace

Command about_command() {
  return {.name = "about",
          .flags = about_flags,
          .handler = about,
          .usage = about_usage,
          .details = about_details};
}

} // namespace jumpring
