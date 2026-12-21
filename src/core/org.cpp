#include "core/org.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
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
  std::vector<PropertyLine> properties;
  std::size_t end = 0; // the line after :END:
};

// The property drawer that starts at line `begin`. As in org, one line that
// isn't a property, or a missing :END:, means there is no property drawer.
std::optional<Drawer> parse_drawer(const std::vector<std::string_view>& lines,
                                   std::size_t begin) {
  if (begin >= lines.size() ||
      !equal_ignoring_case(trim(lines[begin]), ":PROPERTIES:")) {
    return std::nullopt;
  }
  Drawer drawer;
  for (std::size_t i = begin + 1; i < lines.size(); ++i) {
    if (equal_ignoring_case(trim(lines[i]), ":END:")) {
      drawer.end = i + 1;
      return drawer;
    }
    const std::optional<PropertyLine> property = parse_property(lines[i], i);
    if (!property) {
      return std::nullopt;
    }
    drawer.properties.push_back(*property);
  }
  return std::nullopt;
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

  // `field` names the property or part of the file that `value` is in.
  void bad_value(std::size_t line, std::string_view field,
                 std::string_view value, std::string fix) {
    add("bad-value", "can't read", line, field, value, std::move(fix));
  }

  void repeated_value(std::size_t line, std::string_view field,
                      std::string_view value) {
    add("repeated-value", "ignoring repeated", line, field, value,
        "keep only one " + std::string(field));
  }

private:
  void add(const std::string& code, const std::string& problem,
           std::size_t line, std::string_view field, std::string_view value,
           std::string fix) {
    const std::string what = std::string(field) + ' ' + std::string(value);
    findings.push_back(
        {.key = code + ' ' + std::string(item.id.text()) + ' ' + what,
         .item = item.id,
         .message =
             "line " + std::to_string(line + 1) + ": " + problem + ' ' + what,
         .fix = std::move(fix)});
  }
};

// Org's agenda finds SCHEDULED and DEADLINE only with an active timestamp.
constexpr std::string_view active_fix = "write it like <2026-12-22 Tue>";
constexpr std::string_view inactive_fix =
    "write it like [2026-12-22 Tue 09:00]";

// * TODO [#B] Title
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

// *** [2026-12-20 Sun 09:12] author
std::optional<Comment> parse_comment_heading(std::string_view line) {
  if (heading_level(line) != 3) {
    return std::nullopt;
  }
  const std::string_view text = trim(line.substr(3));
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

// Everything after the property drawer: the description and the comments.
void parse_body(const std::vector<std::string_view>& lines, std::size_t begin,
                Parse& parse) {
  Item& item = parse.item;
  bool in_comments = false;
  for (std::size_t i = begin; i < lines.size(); ++i) {
    const std::string_view line = lines[i];
    const std::size_t level = heading_level(line);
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
    if (std::optional<Comment> comment = parse_comment_heading(line)) {
      item.comments.push_back(std::move(*comment));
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
    return unreadable("no-heading", "line 1: no top-level heading",
                      "start the item with a line like: * TODO Title");
  }
  const auto heading = static_cast<std::size_t>(heading_line - lines.begin());
  const std::string at_heading = "line " + std::to_string(heading + 1) + ": ";

  // Find the ID first: every other finding names the item it's about. Org
  // wants the drawer right below the heading or its planning line.
  const bool has_planning =
      heading + 1 < lines.size() && is_planning_line(lines[heading + 1]);
  Drawer drawer =
      parse_drawer(lines, heading + (has_planning ? 2 : 1)).value_or(Drawer{});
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
  if (has_planning) {
    parse_planning(lines[heading + 1], heading + 1, parse);
  }
  parse_properties(std::move(drawer.properties), parse);
  parse_body(lines, drawer.end, parse);
  return {.item = std::move(parse.item), .findings = std::move(parse.findings)};
}

} // namespace jumpring
