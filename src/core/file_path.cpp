#include "core/file_path.hpp"

#include "core/org_lines.hpp"

#include <algorithm>
#include <cstddef>

namespace jumpring {

std::optional<FilePath> FilePath::parse(std::string_view entry) {
  const std::optional<std::string_view> unquoted = unquote(entry);
  if (!unquoted) {
    return std::nullopt;
  }
  const std::string_view text = *unquoted;
  if (text == "~" || text.starts_with("~/") || text.starts_with("~\\")) {
    return FilePath{.kind = FilePath::Kind::home,
                    .path = std::string(text.substr(text == "~" ? 1 : 2))};
  }
  const std::size_t colon = text.find(':');
  const std::string_view path =
      colon == text.npos ? text : text.substr(colon + 1);
  // C:/ would otherwise be a project named C with an absolute path.
  if (colon == 0 || path.starts_with('/') || path.starts_with('\\')) {
    return std::nullopt;
  }
  if (colon == text.npos) {
    return FilePath{.path = std::string(path)};
  }
  return FilePath{.kind = FilePath::Kind::project,
                  .project = std::string(text.substr(0, colon)),
                  .path = std::string(path)};
}

std::string FilePath::text() const {
  switch (kind) {
  case Kind::repo_relative:
    break;
  case Kind::project:
    return quote(project + ':' + path);
  case Kind::home:
    return quote("~/" + path);
  }
  return quote(path);
}

std::string_view take_entry(std::string_view& text) {
  text = trim_left(text);
  std::size_t end = 0;
  if (text.starts_with('"')) {
    end = std::min(text.find('"', 1), text.size());
  }
  end = std::min(text.find_first_of(blanks, end), text.size());
  const std::string_view entry = text.substr(0, end);
  text.remove_prefix(end);
  return entry;
}

std::optional<std::string_view> unquote(std::string_view entry) {
  if (entry.size() >= 2 && entry.starts_with('"') && entry.ends_with('"')) {
    entry = entry.substr(1, entry.size() - 2);
  }
  const bool valid = !entry.empty() && entry.find('"') == entry.npos;
  return valid ? std::optional(entry) : std::nullopt;
}

std::string quote(std::string_view text) {
  const std::string result(text);
  return text.find_first_of(blanks) == text.npos ? result : '"' + result + '"';
}

} // namespace jumpring
