#include "core/org_layout.hpp"

#include "core/finding.hpp"
#include "core/item.hpp"
#include "core/org.hpp"
#include "core/org_head.hpp"
#include "core/org_lines.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jumpring {
namespace {

// An item file in lines, without their line endings.
struct File {
  explicit File(std::string_view text) : lines(split_lines(text)) {
    for (std::string_view& line : lines) {
      if (line.ends_with('\n')) {
        line.remove_suffix(line.ends_with("\r\n") ? 2 : 1);
      }
    }
    head = find_head(lines).value_or(Head{});
  }

  std::vector<std::string_view> lines; // views of the text
  Head head;
};

// A line that write_item() wouldn't write, and what to do about it.
struct Difference {
  std::size_t line; // from 0
  std::string fix;
};

Difference written_as(std::size_t line, std::string_view expected) {
  return {.line = line,
          .fix = "harmless; jr writes it like this: " + std::string(expected)};
}

Difference left_out(std::size_t line) {
  return {.line = line, .fix = "harmless; jr leaves it out"};
}

// Above the heading there's only the #+TODO: line.
std::optional<Difference> compare_top(const File& file, const File& expected) {
  const std::string_view keywords = expected.lines.front();
  const auto end =
      file.lines.begin() + static_cast<std::ptrdiff_t>(file.head.heading);
  const auto found = std::find(file.lines.begin(), end, keywords);
  if (found == end) {
    return Difference{.line = 0,
                      .fix = "org needs this line above the heading, to know "
                             "DROPPED: " +
                             std::string(keywords)};
  }
  for (auto line = file.lines.begin(); line != end; ++line) {
    if (line != found) {
      return left_out(static_cast<std::size_t>(line - file.lines.begin()));
    }
  }
  return std::nullopt;
}

// The dates, sorted. Nothing if there are other blanks on the line than one
// between two dates.
std::optional<std::vector<std::string_view>> dates(std::string_view line) {
  std::vector<std::string_view> result;
  std::string joined;
  for (const PlanningField& field : split_planning(line)) {
    result.push_back(trim(field.text));
    joined += (joined.empty() ? "" : " ") + std::string(result.back());
  }
  if (joined != line) {
    return std::nullopt;
  }
  std::ranges::sort(result);
  return result;
}

// The heading and the planning line. There is at most one of those: a second
// one is a finding.
std::optional<Difference> compare_heading(const File& file,
                                          const File& expected) {
  const std::size_t heading = file.head.heading;
  const std::string_view expected_heading =
      expected.lines[expected.head.heading];
  // Without a title, validate() says what's wrong with the line.
  const bool has_title = !split_heading(expected_heading).title.empty();
  if (has_title && file.lines[heading] != expected_heading) {
    return written_as(heading, expected_heading);
  }
  if (file.head.drawer_line == heading + 1) {
    return std::nullopt;
  }
  if (expected.head.drawer_line == expected.head.heading + 1) {
    return left_out(heading + 1); // it has only names, without dates
  }
  const std::string_view planning = expected.lines[expected.head.heading + 1];
  if (dates(file.lines[heading + 1]) != dates(planning)) {
    return written_as(heading + 1, planning);
  }
  return std::nullopt;
}

std::optional<Difference> compare_drawer(const File& file,
                                         const File& expected) {
  const std::size_t begin = file.head.drawer_line;
  const std::size_t end = file.head.drawer.end;
  for (const auto& [line, text] :
       {std::pair(begin, ":PROPERTIES:"), std::pair(end - 1, ":END:")}) {
    if (file.lines[line] != text) {
      return written_as(line, text);
    }
  }
  const std::vector<PropertyLine>& properties = expected.head.drawer.properties;
  for (const PropertyLine& property : file.head.drawer.properties) {
    const auto same_name = [&](const PropertyLine& other) {
      return equal_ignoring_case(other.name, property.name);
    };
    // First one with the same value: there can be several :NAME+: lines.
    auto found = std::ranges::find_if(properties, [&](const auto& other) {
      return same_name(other) && other.value == property.value;
    });
    if (found == properties.end()) {
      found = std::ranges::find_if(properties, same_name);
    }
    if (found == properties.end()) {
      return left_out(property.line);
    }
    if (file.lines[property.line] != expected.lines[found->line]) {
      return written_as(property.line, expected.lines[found->line]);
    }
  }
  return std::nullopt;
}

// The log, the description and the comments.
std::optional<Difference> compare_body(const File& file, const File& expected) {
  std::size_t line = file.head.drawer.end;
  std::size_t other = expected.head.drawer.end;
  while (line < file.lines.size() && other < expected.lines.size() &&
         file.lines[line] == expected.lines[other]) {
    ++line;
    ++other;
  }
  if (line == file.lines.size() && other == expected.lines.size()) {
    return std::nullopt;
  }
  return Difference{
      .line = std::min(line, file.lines.size() - 1),
      .fix = "harmless; below the properties, jr writes the log in a "
             ":LOGBOOK: drawer, then the description, and then ** Comments, "
             "each starting like *** [2026-12-22 Tue 09:00] author"};
}

bool has_kind(const Drawer& drawer) {
  return std::ranges::any_of(drawer.properties, [](const auto& property) {
    return equal_ignoring_case(property.name, "KIND") &&
           !property.value.empty();
  });
}

// The first line below the comments, if there is one: a heading that isn't a
// comment. The description is all in one place otherwise.
std::optional<std::size_t> line_below_comments(const ParsedItem& parsed) {
  for (std::size_t i = 0; i < parsed.description_lines.size(); ++i) {
    if (parsed.description_lines[i] != parsed.body + i) {
      return parsed.description_lines[i];
    }
  }
  return std::nullopt;
}

} // namespace

std::vector<Finding> layout_notes(std::string_view text,
                                  const ParsedItem& parsed) {
  if (!parsed.item || !parsed.findings.empty()) {
    return {};
  }
  const Item& item = *parsed.item;
  std::vector<Finding> notes;
  const auto add = [&](const std::string& code, std::string message,
                       std::string fix) {
    notes.push_back({.severity = Severity::note,
                     .key = code + ' ' + std::string(item.id.text()),
                     .item = item.id,
                     .message = std::move(message),
                     .fix = std::move(fix)});
  };
  const auto at = [](std::size_t line) {
    return "line " + std::to_string(line + 1) + ": ";
  };

  const File file(text);
  if (item.kind == Kind::note && !has_kind(file.head.drawer)) {
    add("no-kind", "has no :KIND: note",
        "add it to the properties, so that this stays a note if it's dropped "
        "in an editor");
  }
  const std::string new_text = write_item(item);
  const File expected(new_text);
  std::optional<Difference> difference = compare_top(file, expected);
  if (!difference) {
    difference = compare_heading(file, expected);
  }
  if (!difference) {
    difference = compare_drawer(file, expected);
  }
  const std::optional<std::size_t> below = line_below_comments(parsed);
  if (!difference && !below) {
    difference = compare_body(file, expected);
  }
  if (difference) {
    add("layout", at(difference->line) + "not in jr's layout",
        std::move(difference->fix));
  }
  if (below) {
    add("below-comments",
        at(*below) + "below the comments: " + std::string(file.lines[*below]),
        "harmless; jr keeps the comments last: move it above them");
  }
  return notes;
}

} // namespace jumpring
