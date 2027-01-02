#include "cli/file_values.hpp"

#include "cli/args.hpp"
#include "cli/project_names.hpp"
#include "cli/run.hpp"
#include "core/error.hpp"
#include "core/file_path.hpp"
#include "core/finding.hpp"
#include "core/item.hpp"
#include "core/registry.hpp"
#include "core/snapshot.hpp"
#include "core/validate.hpp"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"
#include "store/repo.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

[[noreturn]] void refuse(const std::string& message) {
  throw JrError(message, ExitCode::invalid);
}

[[noreturn]] void refuse_path(const std::string& text, const std::string& why) {
  refuse("can't attach " + text + ": " + why);
}

// With forward slashes. On POSIX, a backslash is part of a name and stays.
std::string generic_text(const std::filesystem::path& path) {
  const std::u8string text = path.generic_u8string();
  return {text.begin(), text.end()};
}

// What comes after `dir` in `path`, both full paths: empty for `dir` itself,
// and null if `path` is somewhere else, or `dir` is empty.
std::optional<std::string> path_below(const std::filesystem::path& path,
                                      const std::filesystem::path& dir) {
  if (dir.empty()) {
    return std::nullopt;
  }
  // Else ~/../x would count as being in ~.
  const std::filesystem::path full = path.lexically_normal();
  std::filesystem::path top = dir.lexically_normal();
  if (!top.has_filename()) {
    top = top.parent_path(); // a slash at the end counts as another part
  }
  const auto top_parts = std::distance(top.begin(), top.end());
  std::filesystem::path start;
  auto part = full.begin();
  for (; part != full.end() && std::distance(full.begin(), part) < top_parts;
       ++part) {
    start /= *part;
  }
  if (!same_path(start, top)) {
    return std::nullopt;
  }
  std::filesystem::path rest;
  for (; part != full.end(); ++part) {
    // After a slash at the end, the last one is empty, and adds that slash.
    rest /= *part;
  }
  return generic_text(rest);
}

// `path` without ".", ".." and double slashes. A slash at the end stays. Null
// if a ".." leads out of the directory that the path starts from.
std::optional<std::string> shortest(std::string_view path) {
  std::vector<std::string_view> names;
  bool is_dir = false; // whether the last part says so
  while (!path.empty()) {
    const std::size_t end = std::min(path.find('/'), path.size());
    const std::string_view name = path.substr(0, end);
    is_dir = end < path.size() || name == "." || name == "..";
    path.remove_prefix(std::min(end + 1, path.size()));
    if (name == "..") {
      if (names.empty()) {
        return std::nullopt;
      }
      names.pop_back();
    } else if (!name.empty() && name != ".") {
      names.push_back(name);
    }
  }
  std::string result;
  for (const std::string_view name : names) {
    result += result.empty() ? "" : "/";
    result += name;
  }
  return is_dir && !names.empty() ? result + '/' : result;
}

// The path that `text` names, as it's typed or as the shell passes it on.
FilePath parse_path(const std::string& text,
                    const std::filesystem::path& home) {
  // As char8_t, because Windows takes plain char for its old encoding.
  const std::filesystem::path path(std::u8string(text.begin(), text.end()));
  if (path.is_absolute()) {
    if (const std::optional<std::string> rest = path_below(path, home)) {
      return {.kind = FilePath::Kind::home, .path = *rest};
    }
  } else if (text.starts_with(':')) {
    refuse_path(text, "the project's name is missing before the colon");
  } else if (const auto file = FilePath::parse(generic_text(path))) {
    return *file;
  }
  refuse_path(text, "a full path only works on this computer; use a path from "
                    "the repo's top directory, NAME:path for another project, "
                    "or ~/path");
}

FilePath file_value(const std::string& text,
                    const std::filesystem::path& home) {
  if (text.empty()) {
    refuse("the path for --file is empty");
  }
  const bool has_control = std::ranges::any_of(text, [](char c) {
    return static_cast<unsigned char>(c) < ' ' || c == '\x7F';
  });
  if (has_control || text.find('"') != std::string::npos) {
    refuse("a path for --file can't have a double quote, a newline or another "
           "control character");
  }

  FilePath file = parse_path(text, home);
  const bool in_home = file.kind == FilePath::Kind::home;
  const std::optional<std::string> path = shortest(file.path);
  if (!path) {
    refuse_path(text, in_home
                          ? "it leads out of the home directory"
                          : "it leads out of the repo; paths start at its top "
                            "directory, not the current one");
  }
  file.path = *path;
  if (file.path.empty() && !in_home) {
    refuse_path(text, "name a file or directory in the repo");
  }
  // Without its ./ in front, ./~/x would be read as a path in the home
  // directory.
  if (FilePath::parse(file.text()) != file) {
    refuse_path(text,
                "put the project's name in front, like NAME:" + file.path);
  }
  return file;
}

// The project that the path is in. Null for one in the home directory, and for
// one without a name if the item isn't in exactly one project: validate()
// reports that.
std::optional<std::string> project_of(const FilePath& file, const Item& item) {
  if (file.kind == FilePath::Kind::project) {
    return file.project;
  }
  if (file.kind == FilePath::Kind::repo_relative && item.projects.size() == 1) {
    return item.projects.front();
  }
  return std::nullopt;
}

// The path as file_values() would store it: by hand, it can be written in a
// longer form.
std::string stored_path(const FilePath& file) {
  const std::filesystem::path path(
      std::u8string(file.path.begin(), file.path.end()));
  return shortest(generic_text(path)).value_or(file.path);
}

// Whether `old` has a path to the same place already, with or without the
// project's name. `file` is one of the paths of `item`.
bool has_path(const Item& old, const FilePath& file, const Item& item) {
  constexpr auto home = FilePath::Kind::home;
  return std::ranges::any_of(old.files, [&](const FilePath& other) {
    return (other.kind == home) == (file.kind == home) &&
           project_of(other, old) == project_of(file, item) &&
           stored_path(other) == file.path;
  });
}

// Whether `old` is in this project, or has a path in it.
bool has_project(const Item& old, const std::string& name) {
  return std::ranges::find(old.projects, name) != old.projects.end() ||
         std::ranges::find(old.files, name, &FilePath::project) !=
             old.files.end();
}

// Refuses a path in a project that isn't in projects.org.
void check_project(const FilePath& file, const ParsedRegistry& registry) {
  // Such as src/main.cpp:42, or ./a:b.txt.
  if (file.project.find('/') != std::string::npos &&
      !unknown_names(registry, {file.project}).empty()) {
    const std::string text = file.project + ':' + file.path;
    refuse_path(text, "what's before the colon isn't a project's name; if the "
                      "colon is part of the file's name, use NAME:" +
                          shortest(text).value_or("path"));
  }
  check_known(registry, {file.project});
}

// The directories on this computer with a repo of the project called `name`.
std::vector<std::filesystem::path> repo_dirs(const std::string& name,
                                             const KnownPlaces& places) {
  const std::vector<Project>& projects = places.registry.projects;
  const auto project = std::ranges::find(projects, name, &Project::name);
  std::vector<std::filesystem::path> dirs;
  if (project == projects.end()) {
    return dirs;
  }
  for (const KnownRepo& repo : places.repos) {
    std::error_code error;
    if (std::ranges::find_first_of(repo.roots, project->roots) !=
            repo.roots.end() &&
        std::filesystem::exists(repo.path / ".git", error)) {
      dirs.push_back(repo.path);
    }
  }
  return dirs;
}

// Whether `path` exists in `dir`, as a directory if it ends in a slash. Also
// true if the system can't tell, for lack of permission, say.
bool is_in(const std::filesystem::path& dir, std::string path) {
  const bool must_be_dir = path.ends_with('/');
  if (must_be_dir) {
    path.pop_back(); // not every system finds a directory with the slash
  }
  const std::filesystem::path below(std::u8string(path.begin(), path.end()));
  if (below.has_root_name()) {
    return false; // C:/Windows: the / below would leave out `dir`
  }
  const std::filesystem::path full = dir / below;
  std::error_code error;
  const std::filesystem::file_type type =
      std::filesystem::status(full, error).type();
  if (type == std::filesystem::file_type::none) { // it can't tell
    return true;
  }
  return must_be_dir ? type == std::filesystem::file_type::directory
                     : type != std::filesystem::file_type::not_found;
}

// Null if `path` exists in one of `dirs`. Else why not, to go after what's
// missing: "isn't in " and `places`, which is what to call `dirs`.
std::optional<std::string>
why_missing(const std::string& path,
            const std::vector<std::filesystem::path>& dirs,
            const std::string& places) {
  const bool found = std::ranges::any_of(
      dirs, [&](const std::filesystem::path& dir) { return is_in(dir, path); });
  if (found) {
    return std::nullopt;
  }
  return (path.ends_with('/') ? "isn't a directory in " : "isn't in ") + places;
}

// "C:/webapp or C:/copy"
std::string either(const std::vector<std::filesystem::path>& dirs) {
  std::string names;
  for (const std::filesystem::path& dir : dirs) {
    names += (names.empty() ? "" : " or ") + generic_text(dir);
  }
  return names;
}

constexpr const char* home_name = "your home directory";

// Like why_missing(), for a path in the store. Also null if it can't be checked
// on this computer.
std::optional<std::string> why_missing(const FilePath& file, const Item& item,
                                       const KnownPlaces& places) {
  const std::string path = stored_path(file);
  if (file.kind == FilePath::Kind::home) {
    if (places.home.empty() || path.empty()) { // empty: it's ~ itself
      return std::nullopt;
    }
    return why_missing(path, {places.home}, home_name);
  }
  const std::optional<std::string> project = project_of(file, item);
  if (!project) {
    return std::nullopt;
  }
  const std::vector<std::filesystem::path> dirs = repo_dirs(*project, places);
  if (dirs.empty()) {
    return std::nullopt;
  }
  return why_missing(path, dirs, either(dirs));
}

// Removes what can be around a path in a sentence, in org or in Markdown, and
// the line after one in a compiler's message, as in :42 or :42:7. Only from the
// ends: src/[id]/a.tsx and src/*.cpp stay whole, or src/ would be left of them.
std::string_view trim_path(std::string_view word) {
  constexpr std::array<std::string_view, 3> brackets = {"()", "[]", "{}"};
  std::size_t old_size = 0;
  do { // until there's nothing more to remove, as in (=src/a.cpp=).
    old_size = word.size();
    word.remove_prefix(std::min(word.find_first_not_of("=~'"), word.size()));
    word = word.substr(0, word.find_last_not_of(".:!?=~'") + 1);
    // Only as a pair: src/* isn't src/.
    if (word.size() > 1 && word.front() == '*' && word.back() == '*') {
      word = word.substr(1, word.size() - 2);
    }
    const std::size_t digits = word.find_last_not_of("0123456789") + 1;
    if (digits > 0 && digits < word.size() && word[digits - 1] == ':') {
      word = word.substr(0, digits - 1);
    }
    for (const std::string_view pair : brackets) {
      // Not those of [id]/a.tsx or src/[id], which are part of the path.
      if (word.starts_with(pair[0]) && word.find(pair[1]) >= word.size() - 1) {
        word.remove_prefix(1);
      }
      if (word.ends_with(pair[1]) && word.find(pair[0]) == word.npos) {
        word.remove_suffix(1);
      }
    }
  } while (word.size() < old_size);
  return word;
}

} // namespace

std::vector<FilePath> file_values(const Args& args,
                                  const std::filesystem::path& home) {
  const std::vector<std::string> texts = args.values("--file");
  if (std::ranges::find(texts, "none") != texts.end()) {
    if (texts.size() > 1) {
      refuse("--file none means no paths, so it can't be used with a path");
    }
    return {};
  }
  std::vector<FilePath> files;
  for (const std::string& text : texts) {
    FilePath file = file_value(text, home);
    if (std::ranges::find(files, file) == files.end()) {
      files.push_back(std::move(file));
    }
  }
  return files;
}

std::vector<std::string> named_files(std::string_view text,
                                     const std::filesystem::path& repo) {
  constexpr std::string_view separators = " \t\r\n`\"<>|,;";
  std::vector<std::string> names;
  while (!text.empty()) {
    const std::size_t end =
        std::min(text.find_first_of(separators), text.size());
    const std::string_view word = trim_path(text.substr(0, end));
    text.remove_prefix(std::min(end + 1, text.size()));
    // Not with a colon: a URL, or a path in another project.
    if (word.find_first_of("./") == word.npos || word.find(':') != word.npos) {
      continue;
    }
    try {
      const std::filesystem::path path =
          std::filesystem::path(std::u8string(word.begin(), word.end()))
              .lexically_normal();
      std::string name = generic_text(path);
      std::error_code error;
      // With a root, `repo / path` would leave the repo, even for another
      // computer. Windows says that a.cpp/ exists if a.cpp does.
      if (!path.has_root_path() && name != "." && *path.begin() != ".." &&
          std::ranges::find(names, name) == names.end() &&
          (path.has_filename()
               ? std::filesystem::exists(repo / path, error)
               : std::filesystem::is_directory(repo / path, error))) {
        names.push_back(std::move(name));
      }
    } catch (const std::system_error&) {
      continue; // not UTF-8, which Windows can't look up
    }
  }
  return names;
}

std::vector<KnownRepo> known_repos(const Invocation& invocation,
                                   const StoreLayout& store) {
  std::vector<KnownRepo> repos = load_path_cache(store);
  const std::optional<std::filesystem::path> path = find_repo(invocation.cwd);
  if (!path || known_roots(repos, *path)) {
    return repos;
  }
  try {
    const std::optional<std::vector<std::string>> roots =
        invocation.root_commits(*path);
    if (roots && !roots->empty()) {
      repos.push_back({.path = *path, .roots = *roots});
      remember_repo(store, repos.back());
    }
  } catch (const std::runtime_error&) { // JrError or std::system_error
    return repos;
  }
  return repos;
}

bool is_attached(const Item& item, const PathPlace& place) {
  return std::ranges::any_of(item.files, [&](const FilePath& file) {
    const std::string text = stored_path(file);
    const std::filesystem::path path(std::u8string(text.begin(), text.end()));
    const auto is_around = [&](const std::filesystem::path& dir) {
      return path_below(place.path, dir / path).has_value();
    };
    if (file.kind == FilePath::Kind::home) {
      return !place.home.empty() && is_around(place.home);
    }
    const std::optional<std::string> project = project_of(file, item);
    return project &&
           std::ranges::any_of(place.repos, [&](const PathPlace::Repo& repo) {
             return std::ranges::find(repo.projects, *project) !=
                        repo.projects.end() &&
                    is_around(repo.dir);
           });
  });
}

std::string check_files(const Item& item, const Item* old,
                        const KnownPlaces& places) {
  std::string unchecked;
  const auto cant_check = [&](const FilePath& file, const std::string& why) {
    unchecked += "can't check that " + file.text() +
                 " exists: jr doesn't know where " + why + "\n";
  };
  const auto check_exists = [](const FilePath& file,
                               const std::vector<std::filesystem::path>& dirs,
                               const std::string& names) {
    if (const auto why = why_missing(file.path, dirs, names)) {
      refuse_path(file.text(), "it " + *why);
    }
  };
  for (const FilePath& file : item.files) {
    if (old != nullptr && has_path(*old, file, item)) {
      continue;
    }
    if (file.kind == FilePath::Kind::home) {
      if (places.home.empty()) {
        cant_check(file, "your home directory is");
      } else if (!file.path.empty()) { // else it's ~ itself
        check_exists(file, {places.home}, home_name);
      }
      continue;
    }
    const std::optional<std::string> project = project_of(file, item);
    if (!project) {
      continue;
    }
    if (file.kind == FilePath::Kind::project &&
        (old == nullptr || !has_project(*old, *project))) {
      check_project(file, places.registry);
    }
    const std::vector<std::filesystem::path> dirs = repo_dirs(*project, places);
    if (dirs.empty()) {
      cant_check(file, "project " + *project +
                           " is on this computer; to tell it, run jr in its "
                           "repo");
      continue;
    }
    check_exists(file, dirs,
                 either(dirs) +
                     "; paths start at the repo's top directory, not the "
                     "current one");
  }
  return unchecked;
}

std::vector<Finding> missing_paths(const Snapshot& snapshot,
                                   const KnownPlaces& places) {
  std::vector<Finding> findings;
  for (const Item& item : snapshot.items()) {
    if (item.status == Status::done || item.status == Status::dropped) {
      continue;
    }
    const std::string id(item.id.text());
    for (const FilePath& file : item.files) {
      if (const auto why = why_missing(file, item, places)) {
        findings.push_back(
            {.severity = Severity::warning,
             .key = "missing-path " + id + ' ' + file.text(),
             .item = item.id,
             .message = "attached path " + file.text() + ' ' + *why,
             .fix = "run: " + replace_files_command(item.id) +
                    "; harmless if it's on a branch that isn't checked out"});
      }
    }
  }
  return findings;
}

} // namespace jumpring
