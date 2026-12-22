#include "core/org_head.hpp"

#include "core/org_lines.hpp"

#include <algorithm>

namespace jumpring {
namespace {

// As in org: ASCII letters and digits, _@#%, and the colons between tags. Org
// also allows letters outside ASCII; here any such character counts as one.
bool is_tag_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80 ||
         std::string_view("_@#%:").find(c) != std::string_view::npos;
}

// The :tag:tag: at the end of the heading, or nothing. They must be a word of
// their own, so "Title:a:" has none.
std::string_view find_tags(std::string_view line) {
  line = trim(line);
  const std::string_view word = line.substr(line.find_last_of(blanks) + 1);
  const bool valid = word.size() >= 3 && word.starts_with(':') &&
                     word.ends_with(':') &&
                     std::ranges::all_of(word, is_tag_char);
  return valid ? word : std::string_view();
}

// Where the next SCHEDULED:, DEADLINE: or CLOSED: starts, or the text's size.
std::size_t find_planning_keyword(std::string_view text) {
  return std::min({text.find("SCHEDULED:"), text.find("DEADLINE:"),
                   text.find("CLOSED:"), text.size()});
}

// The value at the start of `text`: a timestamp up to its closing bracket, or
// else all of it. A timestamp that is never closed ends where the next begins.
std::string_view planning_value(std::string_view text) {
  if (!text.starts_with('<') && !text.starts_with('[')) {
    return text;
  }
  const std::size_t end = std::min(text.find_first_of("<>[]", 1), text.size());
  const bool closed = text.substr(end).find_first_of(">]") == 0;
  return trim(text.substr(0, closed ? end + 1 : end));
}

// :NAME: value. As in org, the name may be anything without blanks.
std::optional<PropertyLine> parse_property(std::string_view line,
                                           std::size_t index) {
  const std::string_view name = take_word(line);
  if (name.size() < 3 || !name.starts_with(':') || !name.ends_with(':')) {
    return std::nullopt;
  }
  return PropertyLine{.name = name.substr(1, name.size() - 2),
                      .value = trim(line),
                      .line = index};
}

// The line with the :END: of the property drawer that starts at line `begin`,
// or nothing if a heading or another drawer comes first: a later :END: belongs
// to that. A line with only :NAME: can be an empty property or start a drawer;
// after a line that isn't a property, it's taken for a drawer.
std::optional<std::size_t>
find_drawer_close(const std::vector<std::string_view>& lines,
                  std::size_t begin) {
  bool only_properties = true;
  for (std::size_t i = begin + 1; i < lines.size(); ++i) {
    const std::string_view line = trim(lines[i]);
    if (equal_ignoring_case(line, ":END:")) {
      return i;
    }
    const std::optional<PropertyLine> property = parse_property(line, i);
    if (heading_level(lines[i]) > 0 || equal_ignoring_case(line, ":LOGBOOK:") ||
        (!only_properties && property && property->value.empty())) {
      break;
    }
    only_properties = only_properties && property.has_value();
  }
  return std::nullopt;
}

// The property drawer that starts at line `begin`. Org ignores the whole
// drawer if one line isn't a property or :END: is missing. Here the item
// should stay loaded, so the other lines still count; without an :END:, the
// drawer stops at the first line that isn't a property.
std::optional<Drawer> parse_drawer(const std::vector<std::string_view>& lines,
                                   std::size_t begin) {
  if (begin >= lines.size() ||
      !equal_ignoring_case(trim(lines[begin]), ":PROPERTIES:")) {
    return std::nullopt;
  }
  const std::optional<std::size_t> close = find_drawer_close(lines, begin);
  Drawer drawer{.closed = close.has_value()};
  std::size_t i = begin + 1;
  for (; i < close.value_or(lines.size()); ++i) {
    // Only reachable without an :END:; it would pass for a property.
    if (equal_ignoring_case(trim(lines[i]), ":LOGBOOK:")) {
      break;
    }
    if (const auto property = parse_property(lines[i], i)) {
      drawer.properties.push_back(*property);
    } else if (drawer.closed) {
      drawer.bad_lines.push_back(i);
    } else {
      break;
    }
  }
  drawer.end = drawer.closed ? i + 1 : i;
  return drawer;
}

} // namespace

Heading split_heading(std::string_view line) {
  Heading heading{.tags = find_tags(line)};
  const std::size_t tags_begin =
      heading.tags.empty()
          ? line.size()
          : static_cast<std::size_t>(heading.tags.data() - line.data());
  // At least the star is left.
  const std::size_t end =
      line.substr(0, tags_begin).find_last_not_of(blanks) + 1;
  heading.tail = line.substr(end);
  std::string_view rest = trim_left(line.substr(1, end - 1)); // after the star

  std::string_view after_word = rest;
  const std::string_view word = take_word(after_word);
  if (word == "TODO" || word == "DONE" || word == "DROPPED") {
    heading.keyword = word;
    rest = trim_left(after_word);
  }
  // Org's priorities are [#A] to [#Z]. Anything else is part of the title.
  if (rest.size() >= 4 && rest.starts_with("[#") && rest[3] == ']' &&
      rest[2] >= 'A' && rest[2] <= 'Z') {
    heading.priority = rest.substr(0, 4);
    rest = trim_left(rest.substr(4));
  }
  heading.title = rest;
  return heading;
}

bool is_planning_line(std::string_view line) {
  line = trim(line);
  return !line.empty() && find_planning_keyword(line) == 0;
}

std::vector<PlanningField> split_planning(std::string_view line) {
  std::vector<PlanningField> fields;
  line = trim(line);
  while (!line.empty()) { // each round reads one field, up to the next keyword
    const std::size_t colon = line.find(':');
    const std::size_t next =
        colon + 1 + find_planning_keyword(line.substr(colon + 1));
    const std::string_view text = line.substr(0, next);
    std::string_view rest = trim(text.substr(colon + 1));
    const std::string_view value = planning_value(rest);
    rest.remove_prefix(value.size());
    std::string_view range_end;
    if (rest.starts_with("--<") || rest.starts_with("--[")) {
      range_end = rest.substr(0, 2 + planning_value(rest.substr(2)).size());
      rest.remove_prefix(range_end.size());
    }
    fields.push_back({.name = text.substr(0, colon),
                      .value = value,
                      .range_end = range_end,
                      .extra = trim(rest),
                      .text = text});
    line.remove_prefix(next);
  }
  return fields;
}

std::optional<Head> find_head(const std::vector<std::string_view>& lines) {
  const auto heading = std::ranges::find(lines, std::size_t{1}, heading_level);
  if (heading == lines.end()) {
    return std::nullopt;
  }
  Head head{.heading = static_cast<std::size_t>(heading - lines.begin())};
  // Org wants the drawer right below the heading or its planning line, but a
  // union merge can leave several of both above it.
  head.drawer_line = head.heading + 1;
  while (head.drawer_line < lines.size() &&
         (heading_level(lines[head.drawer_line]) == 1 ||
          is_planning_line(lines[head.drawer_line]))) {
    ++head.drawer_line;
  }
  head.drawer = parse_drawer(lines, head.drawer_line).value_or(Drawer{});
  return head;
}

} // namespace jumpring
