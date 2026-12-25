#include "core/registry.hpp"

#include "core/file_path.hpp"
#include "core/org_lines.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace jumpring {
namespace {

constexpr std::string_view private_flag = ":PRIVATE:";

// - NAME :: :PRIVATE: HASH HASH PATH
struct ProjectLine {
  std::string_view name;
  std::vector<std::string_view> roots = {};
  std::vector<std::string_view> paths = {};
  bool is_private = false;
  std::vector<std::string_view> bad_values = {};
  std::size_t roots_end = 0; // where another hash can go: before any path
};

// Git writes hashes in lower case: 40 digits, or 64 in a SHA-256 repo.
bool is_hash(std::string_view word) {
  return (word.size() == 40 || word.size() == 64) &&
         word.find_first_not_of("0123456789abcdef") == word.npos;
}

bool is_absolute_path(std::string_view text) {
  const auto is_slash = [](char c) { return c == '/' || c == '\\'; };
  if (text.starts_with('~')) {
    return text.size() == 1 || is_slash(text[1]);
  }
  const bool drive = text.size() >= 3 && text[1] == ':' && is_slash(text[2]) &&
                     ((text[0] >= 'A' && text[0] <= 'Z') ||
                      (text[0] >= 'a' && text[0] <= 'z'));
  return drive || (!text.empty() && is_slash(text[0]));
}

bool is_flag(std::string_view word) {
  return equal_ignoring_case(word, private_flag);
}

// Removes a path from the start of `text` and returns it. It may contain
// spaces, so it goes on until a flag, a hash or the end. Those would be lost
// as part of the path, and the project would be public without its flag.
std::string_view take_path(std::string_view& text) {
  text = trim_left(text);
  std::string_view rest = text;
  std::size_t size = 0;
  while (true) {
    const std::string_view word = take_word(rest);
    if (word.empty() || is_flag(word) || is_hash(word)) {
      break;
    }
    size = text.size() - rest.size();
  }
  const std::string_view path = text.substr(0, size);
  text.remove_prefix(size);
  return path;
}

// Whether there's something to read in the line: it's not blank or a comment.
bool has_content(std::string_view line) {
  line = trim(line);
  return !line.empty() && !line.starts_with('#');
}

// Nothing if the line doesn't start with "- NAME ::".
std::optional<ProjectLine> split_project(std::string_view line) {
  std::string_view rest = trim(line);
  const std::string_view bullet = take_word(rest);
  const std::optional<std::string_view> name = unquote(take_entry(rest));
  if ((bullet != "-" && bullet != "+") || !name || take_word(rest) != "::") {
    return std::nullopt;
  }

  ProjectLine result = {.name = *name};
  // `rest` always points into `line`, at the end of the last word taken.
  const auto position = [&] {
    return static_cast<std::size_t>(rest.data() - line.data());
  };
  result.roots_end = position();
  while (!trim(rest).empty()) {
    if (is_absolute_path(trim(rest))) {
      result.paths.push_back(take_path(rest));
      continue;
    }
    const std::string_view word = take_word(rest);
    if (is_hash(word)) {
      result.roots.push_back(word);
    } else if (is_flag(word)) {
      result.is_private = true;
    } else {
      result.bad_values.push_back(word);
    }
    if (result.paths.empty()) {
      result.roots_end = position();
    }
  }
  return result;
}

void add_if_new(std::vector<std::string>& list, std::string_view text) {
  if (std::ranges::find(list, text) == list.end()) {
    list.emplace_back(text);
  }
}

Finding warning(std::size_t line, std::string key, const std::string& what,
                std::string fix) {
  return {.severity = Severity::warning,
          .key = std::move(key),
          .message = "projects.org, line " + std::to_string(line + 1) +
                     ": can't read " + what,
          .fix = std::move(fix)};
}

Finding bad_line(std::size_t line, const std::string& text) {
  return warning(line, "bad-project-line " + text, text,
                 "write it like \"- NAME :: HASH\", with quotes around a name "
                 "that has spaces, or start it with # if it's a comment");
}

Finding bad_value(std::size_t line, const std::string& name,
                  const std::string& value) {
  return warning(line, "bad-project-value " + name + ' ' + value,
                 value + " in project " + name,
                 "write the full hashes of root commits, :PRIVATE:, or a path "
                 "that starts with ~/, / or a drive like C:/");
}

} // namespace

ParsedRegistry parse_registry(std::string_view text) {
  ParsedRegistry result;
  const std::vector<std::string_view> lines = split_lines(text);
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (!has_content(lines[i])) {
      continue;
    }
    const std::optional<ProjectLine> line = split_project(lines[i]);
    if (!line) {
      result.findings.push_back(bad_line(i, std::string(trim(lines[i]))));
      continue;
    }

    const std::string name(line->name);
    auto project = std::ranges::find(result.projects, name, &Project::name);
    if (project == result.projects.end()) {
      project = result.projects.insert(project, Project{.name = name});
    }
    for (const std::string_view root : line->roots) {
      add_if_new(project->roots, root);
    }
    for (const std::string_view path : line->paths) {
      add_if_new(project->paths, path);
    }
    project->is_private = project->is_private || line->is_private;

    for (const std::string_view value : line->bad_values) {
      result.findings.push_back(bad_value(i, name, std::string(value)));
    }
  }
  return result;
}

std::string add_project(std::string_view text, const Project& project) {
  const std::string newline = text.find("\r\n") == text.npos ? "\n" : "\r\n";
  const std::string start = "- " + quote(project.name) + " ::";
  std::string result(text);
  if (!text.empty() && !text.ends_with('\n')) {
    result += newline;
  }
  result += start;
  if (project.is_private) {
    result += ' ' + std::string(private_flag);
  }
  for (const std::string& root : project.roots) {
    result += ' ' + root;
  }
  for (std::size_t i = 0; i < project.paths.size(); ++i) {
    // A path can have spaces, so the next one needs its own line.
    result += (i == 0 ? "" : newline + start) + ' ' + project.paths[i];
  }
  return result + newline;
}

std::optional<std::string> add_roots(std::string_view text,
                                     std::string_view name,
                                     const std::vector<std::string>& roots) {
  std::vector<std::string> known;
  std::optional<std::size_t> position; // in `text`, where the new ones go
  for (const std::string_view line : split_lines(text)) {
    const std::optional<ProjectLine> project =
        has_content(line) ? split_project(line) : std::nullopt;
    if (!project || project->name != name) {
      continue;
    }
    for (const std::string_view root : project->roots) {
      add_if_new(known, root);
    }
    if (!position) {
      position = static_cast<std::size_t>(line.data() - text.data()) +
                 project->roots_end;
    }
  }
  if (!position) {
    return std::nullopt;
  }

  const std::size_t old_count = known.size();
  for (const std::string& root : roots) {
    add_if_new(known, root);
  }
  std::string added;
  for (std::size_t i = old_count; i < known.size(); ++i) {
    added += ' ' + known[i];
  }
  return std::string(text).insert(*position, added);
}

} // namespace jumpring
