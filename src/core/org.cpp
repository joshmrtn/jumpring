#include "core/org.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <string>
#include <utility>

namespace jumpring {
namespace {

constexpr std::string_view blanks = " \t\r\n";

// Each line keeps its newline, so joining lines gives back the exact text.
std::vector<std::string_view> split_lines(std::string_view text) {
  std::vector<std::string_view> lines;
  while (!text.empty()) {
    const std::size_t newline = text.find('\n');
    const std::size_t size = newline == text.npos ? text.size() : newline + 1;
    lines.push_back(text.substr(0, size));
    text.remove_prefix(size);
  }
  return lines;
}

std::string_view trim_left(std::string_view text) {
  text.remove_prefix(std::min(text.find_first_not_of(blanks), text.size()));
  return text;
}

std::string_view trim(std::string_view text) {
  text = trim_left(text);
  // If nothing is left, npos + 1 wraps around to 0.
  return text.substr(0, text.find_last_not_of(blanks) + 1);
}

// Removes the first word from `text` and returns it; empty at the end.
std::string_view take_word(std::string_view& text) {
  text = trim_left(text);
  const std::string_view word = text.substr(0, text.find_first_of(blanks));
  text.remove_prefix(word.size());
  return word;
}

// ASCII only, like org's own names for drawers and properties.
bool equal_ignoring_case(std::string_view a, std::string_view b) {
  const auto lower = [](char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
  };
  return std::ranges::equal(a, b, {}, lower, lower);
}

// The number of stars if the line is a heading, else 0.
std::size_t heading_level(std::string_view line) {
  const std::size_t stars = std::min(line.find_first_not_of('*'), line.size());
  return line.substr(stars).starts_with(' ') ? stars : 0;
}

// A property with the line it's on, for messages.
struct PropertyLine {
  std::string_view name;
  std::string_view value;
  std::size_t line = 0; // index into the file's lines
};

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

struct Drawer {
  std::vector<PropertyLine> properties = {};
  std::vector<std::size_t> bad_lines = {}; // the ones that aren't properties
  bool closed = false;                     // whether it has an :END:
  std::size_t end = 0;                     // the line after the drawer
};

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

// Removes the first property called `name` and returns it. What nobody takes
// is left over as the item's other properties.
std::optional<PropertyLine> take_property(std::vector<PropertyLine>& properties,
                                          std::string_view name) {
  const auto it = std::ranges::find_if(properties, [&](const auto& property) {
    return equal_ignoring_case(property.name, name);
  });
  if (it == properties.end()) {
    return std::nullopt;
  }
  const PropertyLine found = *it;
  properties.erase(it);
  return found;
}

// The item being filled in, and what's wrong with it.
struct Parse {
  Item item;
  std::vector<Finding> findings = {};

  // `what` is the text the problem is about; with the code and the ID it makes
  // up the key. It may be empty if an item can have the problem only once.
  void add(const std::string& code, std::size_t line,
           const std::string& problem, std::string_view what, std::string fix) {
    const std::string suffix = what.empty() ? "" : ' ' + std::string(what);
    findings.push_back(
        {.key = code + ' ' + std::string(item.id.text()) + suffix,
         .item = item.id,
         .message =
             "line " + std::to_string(line + 1) + ": " + problem + suffix,
         .fix = std::move(fix)});
  }

  // `field` names the property or part of the file that `value` is in.
  void bad_value(std::size_t line, std::string_view field,
                 std::string_view value, std::string fix) {
    add("bad-value", line, "can't read",
        std::string(field) + ' ' + std::string(value), std::move(fix));
  }

  void repeated_value(std::size_t line, std::string_view field,
                      std::string_view value) {
    add("repeated-value", line, "ignoring repeated",
        std::string(field) + ' ' + std::string(value),
        "keep only one " + std::string(field));
  }

  // `first` is the line of the item's own heading.
  void second_heading(std::size_t line, std::size_t first,
                      std::string_view heading, std::string fix) {
    add("second-heading", line,
        "second top-level heading, after line " + std::to_string(first + 1) +
            ':',
        trim(heading), std::move(fix));
  }
};

// Org's agenda finds SCHEDULED and DEADLINE only with an active timestamp.
constexpr std::string_view active_fix = "write it like <2026-12-22 Tue>";
constexpr std::string_view inactive_fix =
    "write it like [2026-12-22 Tue 09:00]";

// As in org: ASCII letters and digits, _@#%, and the colons between tags. Org
// also allows letters outside ASCII; here any such character counts as one.
bool is_tag_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80 ||
         std::string_view("_@#%:").find(c) != std::string_view::npos;
}

// Removes :tag:tag: from the end of `title` and returns the tags. They must
// be a word of their own, so "Title:a:" has none.
std::vector<std::string> take_tags(std::string_view& title) {
  // If there is no blank, npos + 1 wraps around to 0: the whole title.
  const std::size_t begin = title.find_last_of(blanks) + 1;
  std::string_view word = title.substr(begin);
  if (word.size() < 3 || !word.starts_with(':') || !word.ends_with(':') ||
      !std::ranges::all_of(word, is_tag_char)) {
    return {};
  }
  title = trim(title.substr(0, begin));

  std::vector<std::string> tags;
  while (!word.empty()) {
    const std::size_t size = word.find(':'); // word ends with one
    if (size > 0) {
      tags.emplace_back(word.substr(0, size));
    }
    word.remove_prefix(size + 1);
  }
  return tags;
}

// * TODO [#B] Title :tag:tag:
void parse_heading(std::string_view line, std::size_t index, Parse& parse) {
  Item& item = parse.item;
  std::string_view rest = trim(line.substr(1)); // after the star

  std::string_view after_word = rest;
  const std::string_view keyword = take_word(after_word);
  if (keyword == "TODO") {
    item.status = Status::todo;
  } else if (keyword == "DONE") {
    item.status = Status::done;
  } else if (keyword == "DROPPED") {
    item.status = Status::dropped;
  }
  if (item.status != Status::none) {
    rest = trim_left(after_word);
  }

  // Org's priorities are [#A] to [#Z]. Anything else is part of the title.
  if (rest.size() >= 4 && rest.starts_with("[#") && rest[3] == ']' &&
      rest[2] >= 'A' && rest[2] <= 'Z') {
    if (rest[2] <= 'C') {
      item.priority = rest[2] - 'A' + 1;
    } else {
      parse.bad_value(index, "priority", rest.substr(0, 4),
                      "use [#A], [#B] or [#C]");
    }
    rest = trim_left(rest.substr(4));
  }
  item.tags = take_tags(rest);
  item.title = rest;
}

// Where the next SCHEDULED:, DEADLINE: or CLOSED: starts, or the text's size.
std::size_t find_planning_keyword(std::string_view text) {
  return std::min({text.find("SCHEDULED:"), text.find("DEADLINE:"),
                   text.find("CLOSED:"), text.size()});
}

bool is_planning_line(std::string_view line) {
  line = trim(line);
  return !line.empty() && find_planning_keyword(line) == 0;
}

// The value at the start of `text`: a timestamp up to its closing bracket, or
// else one word. A timestamp that is never closed ends where the next begins.
std::string_view planning_value(std::string_view text) {
  if (!text.starts_with('<') && !text.starts_with('[')) {
    return text.substr(0, text.find_first_of(blanks));
  }
  const std::size_t end = std::min(text.find_first_of("<>[]", 1), text.size());
  const bool closed = text.substr(end).find_first_of(">]") == 0;
  return trim(text.substr(0, closed ? end + 1 : end));
}

// SCHEDULED: <...> DEADLINE: <...> CLOSED: [...], in any order. As in org,
// other text on the line is skipped.
void parse_planning(std::string_view line, std::size_t index, Parse& parse) {
  struct Field {
    std::string_view name;
    std::optional<Timestamp>& value;
    std::string_view fix;
  };
  const std::array fields{
      Field{.name = "SCHEDULED",
            .value = parse.item.scheduled,
            .fix = active_fix},
      Field{
          .name = "DEADLINE", .value = parse.item.deadline, .fix = active_fix},
      Field{.name = "CLOSED", .value = parse.item.closed, .fix = inactive_fix}};

  line = trim(line);
  while (!line.empty()) { // each round reads one field, up to the next keyword
    const std::size_t colon = line.find(':');
    const std::string_view name = line.substr(0, colon);
    line.remove_prefix(colon + 1);
    const std::size_t next = find_planning_keyword(line);
    const std::string_view value = planning_value(trim(line.substr(0, next)));
    line.remove_prefix(next);
    if (value.empty()) {
      continue; // counts as absent
    }

    const auto field = std::ranges::find(fields, name, &Field::name);
    const std::optional<Timestamp> time = Timestamp::parse(value);
    if (!time) {
      parse.bad_value(index, name, value, std::string(field->fix));
    } else if (field->value) {
      parse.repeated_value(index, name, value);
    } else {
      field->value = time;
    }
  }
}

// A planning line after the first, as a union merge can leave behind. Org
// reads only the first; this one fills in what that lacks.
void parse_second_planning(std::string_view line, std::size_t index,
                           Parse& parse) {
  parse.add("second-planning", index, "second planning line:", trim(line),
            "keep one line with SCHEDULED, DEADLINE and CLOSED");
  Parse second{.item = {.id = parse.item.id}};
  parse_planning(line, index, second);
  const auto fill = [](std::optional<Timestamp>& value,
                       const std::optional<Timestamp>& other) {
    if (!value) {
      value = other;
    }
  };
  fill(parse.item.scheduled, second.item.scheduled);
  fill(parse.item.deadline, second.item.deadline);
  fill(parse.item.closed, second.item.closed);
  std::ranges::move(second.findings, std::back_inserter(parse.findings));
}

// Removes the first entry of :FILES: or :PROJECT: from `text` and returns it,
// quotes included. An entry that starts with a quote may contain spaces;
// without a closing quote it's all the rest.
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

// The entry without the quotes around it. Nothing if it's empty or has a
// quote anywhere else.
std::optional<std::string_view> unquote(std::string_view entry) {
  if (entry.size() >= 2 && entry.starts_with('"') && entry.ends_with('"')) {
    entry = entry.substr(1, entry.size() - 2);
  }
  const bool valid = !entry.empty() && entry.find('"') == entry.npos;
  return valid ? std::optional(entry) : std::nullopt;
}

// src/auth/, infra:auth/ or ~/.config/git/, or any of these in quotes.
std::optional<FilePath> parse_file_path(std::string_view entry) {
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

void parse_properties(std::vector<PropertyLine> properties, Parse& parse) {
  Item& item = parse.item;
  // An empty value counts as absent.
  const auto take = [&](std::string_view name) {
    std::optional<PropertyLine> property = take_property(properties, name);
    return property && !property->value.empty() ? property : std::nullopt;
  };
  const auto take_timestamp = [&](std::string_view name) {
    std::optional<Timestamp> result;
    if (const auto property = take(name)) {
      result = Timestamp::parse(property->value);
      if (!result) {
        parse.bad_value(property->line, name, property->value,
                        std::string(inactive_fix));
      }
    }
    return result;
  };

  item.created = take_timestamp("CREATED");
  item.last_repeat = take_timestamp("LAST_REPEAT");
  if (const auto author = take("AUTHOR")) {
    item.author = author->value;
  }
  if (const auto summary = take("SUMMARY")) {
    item.summary = summary->value;
  }

  item.kind = item.status == Status::none ? Kind::note : Kind::todo;
  if (const auto kind = take("KIND")) {
    if (kind->value == "note") {
      item.kind = Kind::note;
    } else {
      parse.bad_value(kind->line, "KIND", kind->value,
                      "write note, or remove the property");
    }
  }

  if (auto needs = take("NEEDS")) {
    while (!needs->value.empty()) {
      const std::string_view word = take_word(needs->value);
      if (const std::optional<Id> id = Id::parse(word)) {
        item.needs.push_back(*id);
      } else {
        parse.bad_value(needs->line, "NEEDS", word,
                        "write full 8-character IDs, separated by spaces");
      }
    }
  }
  if (auto projects = take("PROJECT")) {
    while (!projects->value.empty()) {
      const std::string_view entry = take_entry(projects->value);
      if (const std::optional<std::string_view> name = unquote(entry)) {
        item.projects.emplace_back(*name);
      } else {
        parse.bad_value(projects->line, "PROJECT", entry,
                        "write project names, with quotes around any that "
                        "have spaces");
      }
    }
  }
  if (auto files = take("FILES")) {
    while (!files->value.empty()) {
      const std::string_view entry = take_entry(files->value);
      if (std::optional<FilePath> path = parse_file_path(entry)) {
        item.files.push_back(std::move(*path));
      } else {
        parse.bad_value(files->line, "FILES", entry,
                        "write path, project:path or ~/path, with "
                        "quotes around the whole entry if it has spaces");
      }
    }
  }

  for (const PropertyLine& property : properties) {
    item.other_properties.push_back({.name = std::string(property.name),
                                     .value = std::string(property.value)});
  }
}

// *** [2026-12-20 Sun 09:12] author, where the heading has `level` stars.
std::optional<Comment> parse_comment_heading(std::string_view line,
                                             std::size_t level) {
  const std::string_view text = trim(line.substr(level));
  const std::size_t close = text.find(']');
  if (close == text.npos) {
    return std::nullopt;
  }
  const std::optional<Timestamp> time =
      Timestamp::parse(text.substr(0, close + 1));
  if (!time) {
    return std::nullopt;
  }
  Comment comment{.time = *time};
  if (const std::string_view author = trim(text.substr(close + 1));
      !author.empty()) {
    comment.author = author;
  }
  return comment;
}

// The column the text starts in. As in org, a tab reaches the next multiple
// of 8.
std::size_t indentation(std::string_view line) {
  std::size_t column = 0;
  for (const char c : line) {
    if (c == '\t') {
      column += 8 - column % 8;
    } else if (c == ' ') {
      ++column;
    } else {
      break;
    }
  }
  return column;
}

// The line after the :LOGBOOK: drawer that starts at line `begin`, or `begin`
// if there is none. A drawer can't contain a heading.
std::size_t find_logbook_end(const std::vector<std::string_view>& lines,
                             std::size_t begin) {
  if (!equal_ignoring_case(trim(lines[begin]), ":LOGBOOK:")) {
    return begin;
  }
  for (std::size_t i = begin + 1;
       i < lines.size() && heading_level(lines[i]) == 0; ++i) {
    if (equal_ignoring_case(trim(lines[i]), ":END:")) {
      return i + 1;
    }
  }
  return begin;
}

// Whether `text` has the words of `pattern`, in which % stands for a quoted
// state or date that may be missing.
bool matches_log_heading(std::string_view text, std::string_view pattern) {
  while (!trim(pattern).empty()) {
    const std::string_view word = take_word(pattern);
    if (word != "%") {
      if (take_word(text) != word) {
        return false;
      }
      continue;
    }
    text = trim_left(text);
    if (text.starts_with('"')) {
      const std::size_t close = text.find('"', 1);
      if (close == text.npos) {
        return false;
      }
      text.remove_prefix(close + 1);
    }
  }
  return trim(text).empty();
}

// The line after the log entry that starts at line `begin`, or `begin` if
// there is none. Two backslashes at the end of the first line (left out here,
// since they'd continue the comment) announce a note:
//   - State "DONE"       from "TODO"       [2026-12-21 Mon 08:30]
//     A note, indented deeper than the dash. It may contain blank lines, but
//     two in a row end it, as they end any org list item.
std::size_t find_log_entry_end(const std::vector<std::string_view>& lines,
                               std::size_t begin) {
  // Org's defaults (org-log-note-headings), without the timestamp at the end.
  constexpr std::array<std::string_view, 8> headings{
      "State % from %",
      "CLOSING NOTE",
      "Note taken on",
      "Rescheduled from % on",
      "Not scheduled, was % on",
      "New deadline from % on",
      "Removed deadline, was % on",
      "Refiled on"};

  std::string_view first = trim(lines[begin]);
  if (!first.starts_with("- ")) {
    return begin;
  }
  first.remove_prefix(2);
  const bool has_note = first.ends_with("\\\\");
  if (has_note) {
    first = trim(first.substr(0, first.size() - 2));
  }
  const std::size_t time = first.rfind('[');
  if (time == first.npos || !Timestamp::parse(first.substr(time)) ||
      std::ranges::none_of(headings, [&](std::string_view heading) {
        return matches_log_heading(first.substr(0, time), heading);
      })) {
    return begin;
  }

  std::size_t end = begin + 1;
  // `end` stays put on a blank line, which counts only if more text follows.
  for (std::size_t i = end; has_note && i < lines.size() && i <= end + 1; ++i) {
    if (trim(lines[i]).empty()) {
      continue;
    }
    if (indentation(lines[i]) <= indentation(lines[begin])) {
      break;
    }
    end = i + 1;
  }
  return end;
}

// Reads the log entries at line `begin`, the first below the property drawer,
// and returns the line after them. Org leaves blank lines there alone and logs
// below them; blank lines with no log entry after them are description.
std::size_t parse_logbook(const std::vector<std::string_view>& lines,
                          std::size_t begin, Item& item) {
  const auto append = [&](std::size_t from, std::size_t to) {
    for (std::size_t i = from; i < to; ++i) {
      item.logbook += lines[i];
    }
  };
  std::size_t body = begin;
  for (std::size_t i = begin; i < lines.size();) {
    if (trim(lines[i]).empty()) {
      ++i;
      continue;
    }
    if (const std::size_t end = find_logbook_end(lines, i); end != i) {
      append(i + 1, end - 1); // without :LOGBOOK: and :END:
      body = end;
    } else if (const std::size_t after = find_log_entry_end(lines, i);
               after != i) {
      append(i, after);
      body = after;
    } else {
      break;
    }
    i = body;
  }
  return body;
}

// Everything after the log entries: the description and the comments.
// `heading` is the line of the item's own heading.
void parse_body(const std::vector<std::string_view>& lines, std::size_t begin,
                std::size_t heading, Parse& parse) {
  Item& item = parse.item;
  bool in_comments = false;
  for (std::size_t i = begin; i < lines.size(); ++i) {
    const std::string_view line = lines[i];
    const std::size_t level = heading_level(line);
    if (level == 1) {
      parse.second_heading(i, heading, line,
                           "add a star, or move it to an item of its own");
    }
    if (in_comments && (level == 2 || level == 3)) {
      if (std::optional<Comment> comment = parse_comment_heading(line, level)) {
        // Were this a subheading, all comments below it would be lost too.
        if (level == 2) {
          parse.add("wrong-level", i, "comment with two stars:", trim(line),
                    "start each comment with three stars");
        }
        item.comments.push_back(std::move(*comment));
        continue;
      }
    }
    if (level == 1 || level == 2) {
      in_comments = level == 2 && trim(line.substr(2)) == "Comments";
      if (in_comments) {
        continue;
      }
    }
    if (!in_comments) {
      item.description += line;
      continue;
    }
    // Text before the first comment belongs to none, and a level-3 heading
    // without a timestamp was probably meant to start one.
    if (level == 3 || (item.comments.empty() && !trim(line).empty())) {
      parse.bad_value(i, "comment", trim(line),
                      "start each comment with *** [2026-12-22 Tue 09:00]");
    }
    if (!item.comments.empty()) {
      item.comments.back().body += line;
    }
  }
}

ParsedItem unreadable(std::string key, std::string message, std::string fix) {
  return {.findings = {{.key = std::move(key),
                        .message = std::move(message),
                        .fix = std::move(fix)}}};
}

} // namespace

ParsedItem parse_item(std::string_view text) {
  const std::vector<std::string_view> lines = split_lines(text);
  const auto heading_line =
      std::ranges::find(lines, std::size_t{1}, heading_level);
  if (heading_line == lines.end()) {
    const auto deeper = std::ranges::find_if(
        lines, [](std::string_view line) { return heading_level(line) > 1; });
    if (deeper != lines.end()) {
      return unreadable("no-heading",
                        "line " + std::to_string(deeper - lines.begin() + 1) +
                            ": the first heading has more than one star",
                        "give the item's own heading one star, and its "
                        "subheadings two or more");
    }
    return unreadable("no-heading", "line 1: no top-level heading",
                      "start the item with a line like: * TODO Title");
  }
  const auto heading = static_cast<std::size_t>(heading_line - lines.begin());
  const std::string at_heading = "line " + std::to_string(heading + 1) + ": ";

  // Find the ID first: every other finding names the item it's about. Org
  // wants the drawer right below the heading or its planning line, but a union
  // merge can leave several of both above it.
  std::size_t drawer_line = heading + 1;
  while (drawer_line < lines.size() &&
         (heading_level(lines[drawer_line]) == 1 ||
          is_planning_line(lines[drawer_line]))) {
    ++drawer_line;
  }
  Drawer drawer = parse_drawer(lines, drawer_line).value_or(Drawer{});
  const std::optional<PropertyLine> id_property =
      take_property(drawer.properties, "JR_ID");
  if (!id_property) {
    return unreadable("no-id", at_heading + "no :JR_ID: below this heading",
                      "add a property drawer with the ID from the file's name");
  }
  const std::optional<Id> id = Id::parse(id_property->value);
  if (!id) {
    return unreadable("bad-id",
                      "line " + std::to_string(id_property->line + 1) +
                          ": can't read JR_ID " +
                          std::string(id_property->value),
                      "use the ID from the file's name");
  }

  Parse parse{.item = {.id = *id}};
  parse_heading(lines[heading], heading, parse);
  const bool open =
      parse.item.status == Status::todo || parse.item.status == Status::none;
  bool has_planning = false;
  bool below_second = false; // a second heading
  for (std::size_t i = heading + 1; i < drawer_line; ++i) {
    if (heading_level(lines[i]) == 1) {
      parse.second_heading(i, heading, lines[i], "delete the wrong one");
      below_second = true;
      continue;
    }
    const std::optional<Timestamp> closed = parse.item.closed;
    if (has_planning) {
      parse_second_planning(lines[i], i, parse);
    } else {
      parse_planning(lines[i], i, parse);
      has_planning = true;
    }
    // There, CLOSED goes with the other heading's DONE or DROPPED.
    if (below_second && open) {
      parse.item.closed = closed;
    }
  }
  for (const std::size_t i : drawer.bad_lines) {
    const std::string_view line = trim(lines[i]);
    parse.add("bad-drawer-line", i,
              "not a property:", line.empty() ? "(blank line)" : line,
              "remove it from the property drawer");
  }
  if (!drawer.closed) {
    parse.add("open-drawer", drawer_line, "property drawer without :END:", "",
              "add :END: after the last property");
  }
  parse_properties(std::move(drawer.properties), parse);
  const std::size_t body = parse_logbook(lines, drawer.end, parse.item);
  parse_body(lines, body, heading, parse);
  return {.item = std::move(parse.item), .findings = std::move(parse.findings)};
}

} // namespace jumpring
