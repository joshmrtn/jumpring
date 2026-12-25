#include "store/path_cache.hpp"

#include "core/registry.hpp"
#include "platform/platform.hpp"
#include "store/fs.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

// Raise the number with every change to the format.
constexpr std::string_view header = "jumpring paths 1\n";

// After every path. The newline is only there for people who open the file.
constexpr std::string_view line_end("\0\n", 2);

// Hashes separated by single spaces. Nothing if any of it is something else.
std::optional<std::vector<std::string>> parse_roots(std::string_view text) {
  std::vector<std::string> roots;
  while (!text.empty()) {
    const std::size_t space = text.find(' ');
    const std::string_view root = text.substr(0, space);
    if (!is_hash(root) || space == text.size() - 1) {
      return std::nullopt;
    }
    roots.emplace_back(root);
    text.remove_prefix(space == text.npos ? text.size() : space + 1);
  }
  return roots;
}

// Nothing if `text` is empty, or isn't UTF-8 on Windows, which has to convert
// it. On POSIX, a path can have any bytes.
std::optional<std::filesystem::path> parse_path(std::string_view text) {
  if (text.empty()) {
    return std::nullopt;
  }
  try {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
  } catch (const std::system_error&) {
    return std::nullopt;
  }
}

// Whether there's no repo at `path` any more. False if that can't be told.
bool is_gone(const std::filesystem::path& path) {
  std::error_code error;
  return !std::filesystem::exists(path / ".git", error) && !error;
}

} // namespace

std::string write_path_cache(std::span<const KnownRepo> repos) {
  std::string result(header);
  for (const KnownRepo& repo : repos) {
    for (std::size_t i = 0; i < repo.roots.size(); ++i) {
      result += (i == 0 ? "" : " ") + repo.roots[i];
    }
    const std::u8string path = repo.path.u8string();
    result += '\t';
    result.append(path.begin(), path.end());
    result += line_end;
  }
  return result;
}

std::optional<std::vector<KnownRepo>> parse_path_cache(std::string_view text) {
  if (!text.starts_with(header)) {
    return std::nullopt;
  }
  text.remove_prefix(header.size());

  std::vector<KnownRepo> repos;
  while (!text.empty()) {
    const std::size_t end = std::min(text.find('\0'), text.size());
    const std::string_view line = text.substr(0, end);
    const std::size_t tab = line.find('\t');
    text.remove_prefix(end);
    if (!text.starts_with(line_end) || tab == line.npos) {
      return std::nullopt;
    }
    text.remove_prefix(line_end.size());
    std::optional<std::vector<std::string>> roots =
        parse_roots(line.substr(0, tab));
    std::optional<std::filesystem::path> path =
        parse_path(line.substr(tab + 1));
    if (!roots || !path) {
      return std::nullopt;
    }
    repos.push_back({.path = std::move(*path), .roots = std::move(*roots)});
  }
  return repos;
}

std::vector<KnownRepo> load_path_cache(const StoreLayout& store) {
  try {
    return parse_path_cache(read_file(store.paths))
        .value_or(std::vector<KnownRepo>());
  } catch (const std::system_error&) {
    return {}; // missing, as in a new store, or it can't be read
  }
}

std::optional<std::vector<std::string>>
known_roots(std::span<const KnownRepo> repos,
            const std::filesystem::path& path) {
  for (const KnownRepo& repo : repos) {
    if (same_path(repo.path, path)) {
      return repo.roots;
    }
  }
  return std::nullopt;
}

void remember_repo(const StoreLayout& store, const KnownRepo& repo) {
  std::vector<KnownRepo> repos;
  try {
    // Empty if it's missing or damaged. If it can't be read just now, leave it
    // alone: writing it would lose the other repos.
    repos = parse_path_cache(read_if_exists(store.paths))
                .value_or(std::vector<KnownRepo>());
  } catch (const std::system_error&) {
    return;
  }
  if (std::ranges::find(repos, repo) != repos.end()) {
    return;
  }
  std::erase_if(repos, [&](const KnownRepo& other) {
    return same_path(other.path, repo.path) ||
           (other.roots == repo.roots && is_gone(other.path));
  });
  repos.push_back(repo);
  try {
    atomic_write(store.paths, write_path_cache(repos), store.cache);
  } catch (const std::system_error&) {
    return; // git runs there again next time
  }
}

} // namespace jumpring
