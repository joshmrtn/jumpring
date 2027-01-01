#include "core/org.hpp"

#include "core/file_path.hpp"
#include "core/org_head.hpp"
#include "core/org_lines.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <string>
#include <utility>

namespace jumpring {
namespace {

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
  std::vector<std::size_t> description_lines = {};
  std::optional<std::size_t> log_drawer = {};
  std::vector<std::size_t> comment_lines = {};
  std::optional<std::size_t> comments_end = {};

  // `what` is the text the problem is about; with the code and the ID it makes
  // up the key. It may be empty if an item can have the problem only once.
  void add(Severity severity, const std::string& code, std::size_t line,
           const std::string& problem, std::string_view what, std::string fix) {
    const std::string suffix = what.empty() ? "" : ' ' + std::string(what);
    findings.push_back(
        {.severity = severity,
         .key = code + ' ' + std::string(item.id.text()) + suffix,
         .item = item.id,
         .message =
             "line " + std::to_string(line + 1) + ": " + problem + suffix,
         .fix = std::move(fix)});
  }

  // An error, because jr can't use the value. `field` names the property or
  // part of the file that `value` is in.
  void bad_value(std::size_t line, std::string_view field,
                 std::string_view value, std::string fix) {
    add(Severity::error, "bad-value", line, "can't read",
        std::string(field) + ' ' + std::string(value), std::move(fix));
  }

  void repeated_value(std::size_t line, std::string_view field,
                      std::string_view value) {
    const std::string suffix = value.empty() ? "" : ' ' + std::string(value);
    add(Severity::warning, "repeated-value", line, "ignoring repeated",
        std::string(field) + suffix, "keep only one " + std::string(field));
  }

  // `first` is the line of the item's own heading.
  void second_heading(std::size_t line, std::size_t first,
                      std::string_view heading, std::string fix) {
    add(Severity::warning, "second-heading", line,
        "second top-level heading, after line " + std::to_string(first + 1) +
            ':',
        trim(heading), std::move(fix));
  }
};

// Org's agenda finds SCHEDULED and DEADLINE only with an active timestamp, and
// CLOSED only with an inactive one.
constexpr std::string_view active_fix = "write it like <2026-12-22 Tue>";
constexpr std::string_view inactive_fix =
    "write it like [2026-12-22 Tue 09:00]";

// The end of a fix: the command that clears the value. `flag` is one of edit's.
std::string or_remove(const Item& item, const std::string& what,
                      const std::string& flag) {
  return ", or remove " + what + ": jr edit " + std::string(item.id.text()) +
         ' ' + flag + " none";
}

// * TODO [#B] Title :tag:tag:
void parse_heading(std::string_view line, std::size_t index, Parse& parse) {
  Item& item = parse.item;
  const Heading heading = split_heading(line);
  if (heading.keyword == "TODO") {
    item.status = Status::todo;
  } else if (heading.keyword == "DONE") {
    item.status = Status::done;
  } else if (heading.keyword == "DROPPED") {
    item.status = Status::dropped;
  }
  if (!heading.priority.empty()) {
    const char letter = heading.priority[2]; // [#B]
    if (letter <= 'C') {
      item.priority = letter - 'A' + 1;
    } else {
      parse.bad_value(index, "priority", heading.priority,
                      "use [#A], [#B] or [#C]");
    }
  }
  item.title = heading.title;
  std::string_view tags = heading.tags;
  while (!tags.empty()) {
    const std::size_t size = tags.find(':'); // tags end with one
    if (size > 0) {
      item.tags.emplace_back(tags.substr(0, size));
    }
    tags.remove_prefix(size + 1);
  }
}

// SCHEDULED: <...> DEADLINE: <...> CLOSED: [...], in any order. As in org,
// other text on the line doesn't count; it's reported.
void parse_planning(std::string_view line, std::size_t index, Parse& parse) {
  struct Field {
    std::string_view name;
    std::optional<Timestamp>& value;
    bool active;      // whether org expects <...>
    std::string flag; // the one of jr edit, if it has one
  };
  const std::array fields{Field{.name = "SCHEDULED",
                                .value = parse.item.scheduled,
                                .active = true,
                                .flag = "--sched"},
                          Field{.name = "DEADLINE",
                                .value = parse.item.deadline,
                                .active = true,
                                .flag = "--due"},
                          Field{.name = "CLOSED",
                                .value = parse.item.closed,
                                .active = false,
                                .flag = ""}};

  for (const PlanningField& part : split_planning(line)) {
    const auto& [name, value, range_end, extra, text] = part;
    if (value.empty()) {
      continue; // counts as absent
    }
    const auto ignore = [&](std::string_view ignored,
                            const std::string& where) {
      if (!ignored.empty()) {
        parse.add(Severity::warning, "extra-text", index,
                  "ignoring text " + where + " a date:", ignored,
                  "move it to the description");
      }
    };
    const auto field = std::ranges::find(fields, name, &Field::name);
    const std::string fix(field->active ? active_fix : inactive_fix);
    const std::optional<Timestamp> time = Timestamp::parse(value);
    if (time) {
      ignore(weekday_words(value).extra, "in");
    }
    ignore(range_end, "after");
    ignore(extra, "after");
    if (!time) {
      parse.bad_value(index, name, value,
                      field->flag.empty()
                          ? fix
                          : fix + or_remove(parse.item,
                                            "every " + std::string(name),
                                            field->flag));
    } else if (field->value) {
      parse.repeated_value(index, name, value);
    } else {
      field->value = time;
      if (time->active != field->active) {
        parse.add(Severity::warning, "wrong-brackets", index,
                  "org's agenda won't show",
                  std::string(name) + ' ' + std::string(value), fix);
      }
    }
  }
}

// A planning line after the first, as a union merge can leave behind. Org
// reads only the first; this one fills in what that lacks.
void parse_second_planning(std::string_view line, std::size_t index,
                           Parse& parse) {
  parse.add(Severity::warning, "second-planning", index,
            "second planning line:", trim(line),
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

// Reports every property that has the name of one above it. Not :NAME+: lines:
// org adds the values of all of those together.
void report_repeated_properties(const std::vector<PropertyLine>& properties,
                                Parse& parse) {
  for (auto it = properties.begin(); it != properties.end(); ++it) {
    const bool repeated =
        std::any_of(properties.begin(), it, [&](const PropertyLine& above) {
          return equal_ignoring_case(above.name, it->name);
        });
    if (repeated && !it->name.ends_with('+')) {
      parse.repeated_value(it->line, it->name, it->value);
    }
  }
}

// Reports :NAME+: lines for jr's own properties. Org adds their values to
// :NAME:, but jr doesn't use them: a dependency there would go unnoticed.
void report_added_values(const std::vector<PropertyLine>& properties,
                         Parse& parse) {
  constexpr std::array<std::string_view, 9> names{
      "JR_ID", "CREATED", "AUTHOR", "KIND",       "SUMMARY",
      "NEEDS", "PROJECT", "FILES",  "LAST_REPEAT"};
  for (const PropertyLine& property : properties) {
    if (!property.name.ends_with('+') || property.value.empty()) {
      continue;
    }
    const std::string_view base =
        property.name.substr(0, property.name.size() - 1);
    const auto name = std::ranges::find_if(names, [&](std::string_view own) {
      return equal_ignoring_case(own, base);
    });
    if (name != names.end()) {
      parse.bad_value(property.line, property.name, property.value,
                      "move the value to :" + std::string(*name) +
                          ": or remove the line");
    }
  }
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
                        "write full 8-character IDs, separated by spaces" +
                            or_remove(item, "them all", "--needs"));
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
      if (std::optional<FilePath> path = FilePath::parse(entry)) {
        item.files.push_back(std::move(*path));
      } else {
        parse.bad_value(files->line, "FILES", entry,
                        "write path, project:path or ~/path, with "
                        "quotes around the whole entry if it has spaces" +
                            or_remove(item, "them all", "--file"));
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
                          std::size_t begin, Parse& parse) {
  std::string first_drawer;
  std::string others;
  const auto append = [&](std::string& log, std::size_t from, std::size_t to) {
    for (std::size_t i = from; i < to; ++i) {
      log += lines[i];
    }
  };
  std::size_t body = begin;
  for (std::size_t i = begin; i < lines.size();) {
    if (trim(lines[i]).empty()) {
      ++i;
      continue;
    }
    if (const std::size_t end = find_logbook_end(lines, i); end != i) {
      // Without :LOGBOOK: and :END:.
      append(parse.log_drawer ? others : first_drawer, i + 1, end - 1);
      if (!parse.log_drawer) {
        parse.log_drawer = i;
      }
      body = end;
    } else if (const std::size_t after = find_log_entry_end(lines, i);
               after != i) {
      append(others, i, after);
      body = after;
    } else {
      if (equal_ignoring_case(trim(lines[i]), ":LOGBOOK:")) {
        parse.add(Severity::warning, "open-logbook", i,
                  "logbook without :END:", "",
                  "add :END: after the last log entry");
      }
      break;
    }
    i = body;
  }
  parse.item.logbook = first_drawer + others;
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
          parse.add(Severity::warning, "wrong-level", i,
                    "comment with two stars:", trim(line),
                    "start each comment with three stars");
        }
        item.comments.push_back(std::move(*comment));
        parse.comments_end = i + 1;
        continue;
      }
    }
    if (level == 1 || level == 2) {
      in_comments = level == 2 && trim(line.substr(2)) == "Comments";
      if (in_comments) {
        parse.comments_end = i + 1;
        continue;
      }
    }
    if (!in_comments) {
      item.description += line;
      parse.description_lines.push_back(i);
      continue;
    }
    parse.comments_end = i + 1;
    // Text before the first comment belongs to none, and a level-3 heading
    // without a timestamp was probably meant to start one.
    if (level == 3 || (item.comments.empty() && !trim(line).empty())) {
      parse.bad_value(i, "comment", trim(line),
                      "start each comment with *** [2026-12-22 Tue 09:00]");
    }
    if (!item.comments.empty()) {
      item.comments.back().body += line;
      parse.comment_lines.push_back(i);
    }
  }
}

ParsedItem unreadable(const Id& file_id, const std::string& code,
                      std::size_t line, const std::string& problem,
                      std::string fix) {
  Parse parse{.item = {.id = file_id}};
  parse.add(Severity::error, code, line, problem, "", std::move(fix));
  return {.findings = std::move(parse.findings)};
}

} // namespace

ParsedItem parse_item(std::string_view text, const Id& file_id) {
  const std::vector<std::string_view> lines = split_lines(text);
  std::optional<Head> head = find_head(lines);
  if (!head) {
    const auto deeper = std::ranges::find_if(
        lines, [](std::string_view line) { return heading_level(line) > 1; });
    if (deeper != lines.end()) {
      return unreadable(file_id, "no-heading",
                        static_cast<std::size_t>(deeper - lines.begin()),
                        "the first heading has more than one star",
                        "give the item's own heading one star, and its "
                        "subheadings two or more");
    }
    return unreadable(file_id, "no-heading", 0, "no top-level heading",
                      "start the item with a line like: * TODO Title");
  }
  auto& [heading, drawer_line, drawer] = *head;

  // Taking a property removes it, but a repeat is one of any line above it.
  const std::vector<PropertyLine> all_properties = drawer.properties;
  // The ID comes first: with another item's ID, the rest is probably about that
  // item too.
  const std::optional<PropertyLine> id_property =
      take_property(drawer.properties, "JR_ID");
  if (!id_property) {
    return unreadable(file_id, "no-id", heading,
                      "no :JR_ID: below this heading",
                      "add a property drawer with the ID from the file's name");
  }
  const std::optional<Id> id = Id::parse(id_property->value);
  if (!id) {
    return unreadable(file_id, "bad-id", id_property->line,
                      "can't read JR_ID " + std::string(id_property->value),
                      "use the ID from the file's name");
  }
  if (*id != file_id) {
    const std::string other(id->text());
    return unreadable(file_id, "wrong-id", id_property->line,
                      "JR_ID " + other + " isn't the ID in the file's name",
                      "change it to " + std::string(file_id.text()) +
                          ", or delete the file if it's a copy of " + other);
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
    parse.add(Severity::warning, "bad-drawer-line", i,
              "not a property:", line.empty() ? "(blank line)" : line,
              "remove it from the property drawer");
  }
  if (!drawer.closed) {
    parse.add(Severity::warning, "open-drawer", drawer_line,
              "property drawer without :END:", "",
              "add :END: after the last property");
  }
  report_repeated_properties(all_properties, parse);
  report_added_values(all_properties, parse);
  parse_properties(std::move(drawer.properties), parse);
  const std::size_t body = parse_logbook(lines, drawer.end, parse);
  parse_body(lines, body, heading, parse);
  return {.item = std::move(parse.item),
          .findings = std::move(parse.findings),
          .body = body,
          .description_lines = std::move(parse.description_lines),
          .log_drawer = parse.log_drawer,
          .comment_lines = std::move(parse.comment_lines),
          .comments_end = parse.comments_end};
}

} // namespace jumpring
