#include "core/file_path.hpp"
#include "core/item.hpp"
#include "core/org.hpp"
#include "core/org_head.hpp"
#include "core/org_lines.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jumpring {
namespace {

std::string_view keyword(Status status) {
  switch (status) {
  case Status::none:
    return "";
  case Status::todo:
    return "TODO";
  case Status::done:
    return "DONE";
  case Status::dropped:
    return "DROPPED";
  }
  return "";
}

std::string priority_text(std::optional<int> priority) {
  return priority
             ? std::string("[#") + static_cast<char>('A' + *priority - 1) + ']'
             : "";
}

// * TODO [#B] Title :tag:tag:
std::string heading_line(const Item& item) {
  std::string line = "*";
  if (item.status != Status::none) {
    line += ' ' + std::string(keyword(item.status));
  }
  if (item.priority) {
    line += ' ' + priority_text(item.priority);
  }
  line += ' ' + item.title;
  if (!item.tags.empty()) {
    line += " :";
    for (const std::string& tag : item.tags) {
      line += tag + ':';
    }
  }
  return line + '\n';
}

// SCHEDULED: <...> DEADLINE: <...> CLOSED: [...], or nothing without any.
std::string planning_line(const Item& item) {
  std::string line;
  const auto add = [&](std::string_view name,
                       const std::optional<Timestamp>& time) {
    if (time) {
      line += line.empty() ? "" : " ";
      line += std::string(name) + ": " + time->text();
    }
  };
  add("SCHEDULED", item.scheduled);
  add("DEADLINE", item.deadline);
  add("CLOSED", item.closed);
  return line.empty() ? "" : line + '\n';
}

// Without a newline. Values line up as Emacs aligns them
// (org-property-format, "%-10s %s").
std::string property_text(std::string_view name, std::string_view value) {
  constexpr std::size_t name_width = 10;
  std::string line = ':' + std::string(name) + ':';
  if (!value.empty()) {
    if (line.size() < name_width) {
      line.resize(name_width, ' ');
    }
    line += ' ' + std::string(value);
  }
  return line;
}

// The entries as text, separated by spaces.
template <typename Entry, typename ToText>
std::string join(const std::vector<Entry>& entries, ToText to_text) {
  std::string result;
  for (const Entry& entry : entries) {
    result += result.empty() ? "" : " ";
    result += std::invoke(to_text, entry);
  }
  return result;
}

std::string id_text(const Id& id) { return std::string(id.text()); }

std::string property_drawer(const Item& item) {
  std::string drawer = ":PROPERTIES:\n";
  // Leaves out what the item doesn't have.
  const auto add = [&](std::string_view name, std::string_view value) {
    if (!value.empty()) {
      drawer += property_text(name, value) + '\n';
    }
  };
  add("JR_ID", item.id.text());
  add("CREATED", item.created ? item.created->text() : "");
  add("KIND", item.kind == Kind::note ? "note" : "");
  add("AUTHOR", item.author.value_or(""));
  add("SUMMARY", item.summary.value_or(""));
  add("NEEDS", join(item.needs, id_text));
  add("PROJECT", join(item.projects, quote));
  add("FILES", join(item.files, &FilePath::text));
  add("LAST_REPEAT", item.last_repeat ? item.last_repeat->text() : "");
  for (const Property& property : item.other_properties) {
    drawer +=
        property_text(property.name, property.value) + '\n'; // even if empty
  }
  return drawer + ":END:\n";
}

// Raw text, with a newline at the end so that the next part starts a line.
std::string whole_lines(const std::string& text) {
  return text.empty() || text.ends_with('\n') ? text : text + '\n';
}

constexpr std::string_view comments_heading = "** Comments";

// *** [2026-12-20 Sun 09:12] author, without a newline.
std::string comment_heading(const Comment& comment) {
  return "*** " + comment.time.text() +
         (comment.author ? ' ' + *comment.author : "");
}

// An existing file being changed. Removed lines become empty and new ones are
// kept apart, so the indexes that `head` holds stay valid.
struct Update {
  std::vector<std::string_view> old_lines; // what the views in `head` point to
  Head head;
  std::vector<std::string> lines;
  std::vector<std::string> added; // for each line, the new ones below it
  std::string newline;            // "\n" or "\r\n"
  std::string indentation;        // of the property drawer

  // The property that counts: the first with this name, even if it's empty.
  [[nodiscard]] const PropertyLine* find_property(std::string_view name) const {
    const auto it =
        std::ranges::find_if(head.drawer.properties, [&](const auto& property) {
          return equal_ignoring_case(property.name, name);
        });
    return it == head.drawer.properties.end() ? nullptr : &*it;
  }

  void insert_below(std::size_t index, const std::string& line) {
    added[index] += indentation + line + newline;
  }

  // Unlike insert_below(), for text that isn't in the head: of any number of
  // lines, which get the file's line endings. Blank ones aren't indented.
  void insert_text_below(std::size_t index, std::string_view text,
                         std::string_view indent = "") {
    for (std::string_view line : split_lines(text)) {
      if (line.ends_with('\n')) {
        line.remove_suffix(line.ends_with("\r\n") ? 2 : 1);
      }
      added[index] += trim(line).empty() ? "" : indent;
      added[index] += std::string(line) + newline;
    }
  }

  [[nodiscard]] std::string text() const {
    std::string result;
    for (std::size_t i = 0; i < lines.size(); ++i) {
      result += lines[i];
      // The file's last line may lack a newline.
      if (!added[i].empty() && !result.ends_with('\n')) {
        result += newline;
      }
      result += added[i];
    }
    return result;
  }
};

// The blanks at the end of `line`, newline included.
std::string_view trailing_blanks(std::string_view line) {
  return line.substr(line.find_last_not_of(blanks) + 1);
}

std::string_view leading_blanks(std::string_view line) {
  return line.substr(0, line.size() - trim_left(line).size());
}

// Keeps the tags as they are, and the blanks around them. Without tags, only
// the newline stays: after "* TODO ", a new title would leave a blank at the
// end.
void update_heading(const Item& old, const Item& item, Update& update) {
  if (item.status == old.status && item.priority == old.priority &&
      item.title == old.title) {
    return;
  }
  const Heading heading = split_heading(update.old_lines[update.head.heading]);
  // An unchanged priority may be one that jr can't read, like [#D].
  const std::string priority = item.priority == old.priority
                                   ? std::string(heading.priority)
                                   : priority_text(item.priority);
  std::string line = "*";
  for (const std::string_view word :
       {keyword(item.status), std::string_view(priority),
        std::string_view(item.title)}) {
    if (!word.empty()) {
      line += ' ' + std::string(word);
    }
  }
  std::string_view tail = heading.tail;
  if (heading.tags.empty()) {
    tail.remove_prefix(std::min(tail.find_first_of("\r\n"), tail.size()));
    line += line == "*" ? " " : ""; // without it, this isn't a heading
  }
  update.lines[update.head.heading] = line + std::string(tail);
}

// `text`, one line, as a line for the description. If it would be more than
// text there, such as a heading, a log entry or the start of a drawer, it gets
// words in front.
std::string plain_line(const std::string& text, const Id& id) {
  const std::string line = text + '\n';
  const ParsedItem parsed = parse_item(
      write_item({.id = id, .title = "Title", .description = line}), id);
  // If the item's drawer has no :END:, a line like ":name: value" would be in
  // it, which the new file above doesn't show.
  const bool plain = !line.starts_with(':') && heading_level(line) == 0 &&
                     parsed.item && parsed.item->description == line;
  return (plain ? "" : "After the date: ") + line;
}

// Whether `value`, from a planning line, ends with a bracket. If not, it's all
// the text up to the next field, so it can have words that aren't the date's.
bool has_brackets(std::string_view value) {
  return (value.starts_with('<') || value.starts_with('[')) &&
         (value.ends_with('>') || value.ends_with(']'));
}

// Whether `text` can go at the end of a planning line without becoming part of
// the last date, as it would if that has no closing bracket.
bool stays_extra(const std::string& planning, const std::string& text) {
  return split_planning(planning + ' ' + text).back().extra.ends_with(text);
}

// There can be several planning lines after a union merge, and a field can be
// on them more than once. As in parse_item(), the first that can be read
// counts. Notes text that was after dates and can't stay on its line: a line
// for each planning line, for the description.
void update_planning(const Item& old, const Item& item, const Clear& clear,
                     Update& update, UpdateNotes& notes) {
  struct Field {
    std::string_view name;
    std::string_view value = {};
    std::string_view range_end = {};
    std::string_view extra = {};
    std::string text = {}; // the new text; the views are of the old one
  };
  struct Line {
    std::size_t index;
    std::vector<Field> fields = {};
    std::string extra = {};  // the text after dates that were removed
    bool extra_stays = true; // if a date is left
    bool changed = false;
  };
  std::vector<Line> lines;
  for (std::size_t i = update.head.heading + 1; i < update.head.drawer_line;
       ++i) {
    if (!is_planning_line(update.old_lines[i])) {
      continue; // a second heading
    }
    Line line{.index = i};
    for (const PlanningField& field : split_planning(update.old_lines[i])) {
      line.fields.push_back({.name = field.name,
                             .value = field.value,
                             .range_end = field.range_end,
                             .extra = field.extra,
                             .text = std::string(field.text)});
    }
    lines.push_back(std::move(line));
  }
  const bool is_new = lines.empty();
  if (is_new) {
    lines.push_back({.index = update.head.heading});
  }

  // Before a field's date is replaced or removed: notes what goes with it
  // although jr can't read it, and returns the text to keep.
  const auto drop_date = [&](const Field& field) {
    const auto note = [&](const std::string& text) {
      if (!text.empty()) {
        notes.removed.push_back(std::string(field.name) + ' ' + text);
      }
    };
    std::string_view words; // in the date, but not part of it
    if (Timestamp::parse(field.value)) {
      const WeekdayWords weekday = weekday_words(field.value);
      note(std::string(weekday.unknown));
      note(std::string(field.range_end));
      words = weekday.extra;
    } else {
      words = field.value;
      const std::string_view date =
          has_brackets(words) ? std::exchange(words, "") : take_word(words);
      note(std::string(date) + std::string(field.range_end));
    }
    return std::string(
        trim(std::string(trim(words)) + ' ' + std::string(field.extra)));
  };
  const auto set = [&](std::string_view name, const Timestamp& time) {
    Line* found_line = nullptr;
    Field* found = nullptr;
    bool readable = false;
    for (Line& line : lines) {
      for (Field& field : line.fields) {
        if (field.name != name || readable) {
          continue;
        }
        readable = Timestamp::parse(field.value).has_value();
        if (readable || found == nullptr) {
          found_line = &line;
          found = &field;
        }
      }
    }
    if (found == nullptr) {
      found_line = &lines.front();
      found = &found_line->fields.emplace_back(Field{.name = name});
    }
    const std::string kept = drop_date(*found);
    found->text = std::string(name) + ": " + time.text() + ' ';
    if (has_brackets(found->value)) {
      found->text += kept;
    } else if (!kept.empty()) {
      found_line->extra += ' ' + kept;
      found_line->extra_stays = false; // it would be a new problem
    }
    found_line->changed = true;
  };
  // From every line, or the next one would count instead.
  const auto remove = [&](std::string_view name, bool even_unreadable) {
    for (Line& line : lines) {
      std::erase_if(line.fields, [&](const Field& field) {
        if (field.name != name || field.value.empty()) {
          return false;
        }
        if (!even_unreadable && !Timestamp::parse(field.value)) {
          return false;
        }
        const std::string kept = drop_date(field);
        if (!kept.empty()) {
          line.extra += ' ' + kept;
          // Text of a date without brackets would be a new problem elsewhere.
          line.extra_stays = line.extra_stays && has_brackets(field.value);
        }
        line.changed = true;
        return true;
      });
    }
  };
  const auto change =
      [&](std::string_view name, const std::optional<Timestamp>& from,
          const std::optional<Timestamp>& to, bool even_unreadable) {
        if (to && to != from) {
          set(name, *to);
        } else if (!to && (from || even_unreadable)) {
          remove(name, even_unreadable);
        }
      };
  change("SCHEDULED", old.scheduled, item.scheduled, clear.scheduled);
  change("DEADLINE", old.deadline, item.deadline, clear.deadline);
  change("CLOSED", old.closed, item.closed, false);

  for (Line& line : lines) {
    if (!line.changed) {
      continue;
    }
    // Text after a removed date moves to the end: the line must start with a
    // field, or it isn't a planning line. After an empty field, it would be
    // read as that field's value.
    const std::string extra(trim(line.extra));
    if (!extra.empty()) {
      std::erase_if(line.fields, [](const Field& field) {
        return trim(field.text).ends_with(':') && field.value.empty();
      });
    }
    std::string text;
    for (const Field& field : line.fields) {
      // The line's last field has no blank after it.
      const bool joined = text.empty() || !trailing_blanks(text).empty();
      text += (joined ? "" : " ") + field.text;
    }
    text = trim(text);
    if (!extra.empty()) {
      if (!text.empty() && line.extra_stays && stays_extra(text, extra)) {
        text += ' ' + extra;
      } else {
        notes.moved += plain_line(extra, item.id);
      }
    }
    if (is_new) {
      update.insert_below(line.index, text);
    } else if (text.empty()) {
      update.lines[line.index].clear();
    } else {
      const std::string_view old_line = update.old_lines[line.index];
      update.lines[line.index] = std::string(leading_blanks(old_line)) + text +
                                 std::string(trailing_blanks(old_line));
    }
  }
}

// The line that new properties go below: the drawer's last property, or the
// last one above a line that isn't a property. What's below such a line may be
// description, if the drawer lost its :END: and a later one was taken for it.
std::size_t last_property_line(const Drawer& drawer) {
  if (!drawer.bad_lines.empty()) {
    return drawer.bad_lines.front() - 1;
  }
  return drawer.end - (drawer.closed ? 2 : 1);
}

// An empty value removes the property.
void set_property(std::string_view name, const std::string& value,
                  Update& update) {
  const Drawer& drawer = update.head.drawer;
  const PropertyLine* property = update.find_property(name);
  if (property == nullptr) {
    if (!value.empty()) {
      update.insert_below(last_property_line(drawer),
                          property_text(name, value));
    }
    return;
  }
  const std::string_view old_line = update.old_lines[property->line];
  std::string& line = update.lines[property->line];
  if (!value.empty() && !property->value.empty()) {
    line.replace(
        static_cast<std::size_t>(property->value.data() - old_line.data()),
        property->value.size(), value);
    return;
  }
  // Without the first of several, the second would count: leave it, empty.
  const bool repeated =
      std::ranges::count_if(drawer.properties, [&](const auto& other) {
        return equal_ignoring_case(other.name, name);
      }) > 1;
  if (value.empty() && !repeated) {
    line.clear();
    return;
  }
  // Below a line that isn't a property, an empty one looks like the start of
  // another drawer.
  if (value.empty() && last_property_line(drawer) < property->line) {
    line.clear();
    update.insert_below(last_property_line(drawer),
                        property_text(property->name, value));
    return;
  }
  line = std::string(leading_blanks(old_line)) +
         property_text(property->name, value) +
         std::string(trailing_blanks(old_line));
}

// The list `text`, changed to hold `entries`. An entry that stays keeps its
// spelling. Those that `read` can't read stay too, but go last: one that opens
// a quote and never closes it would swallow what follows.
template <typename Entry, typename Take, typename Read, typename ToText>
std::string update_list(std::string_view text,
                        const std::vector<Entry>& entries, Take take, Read read,
                        ToText to_text) {
  std::vector<std::string> result;
  std::vector<std::string> unreadable;
  auto next = entries.begin();
  while (!trim(text).empty()) {
    const std::string_view word = take(text);
    const auto entry = read(word);
    if (!entry) {
      unreadable.emplace_back(word);
    } else if (next != entries.end() && *entry == *next) {
      result.emplace_back(word);
      ++next;
    }
  }
  for (; next != entries.end(); ++next) {
    result.push_back(std::invoke(to_text, *next));
  }
  std::ranges::move(unreadable, std::back_inserter(result));
  return join(result, std::identity());
}

// Removes the list `name`, and notes the entries that `read` can't read.
template <typename Take, typename Read>
void clear_list(const std::string& name, Take take, Read read, Update& update,
                UpdateNotes& notes) {
  const PropertyLine* property = update.find_property(name);
  if (property == nullptr || property->value.empty()) {
    return;
  }
  std::string_view rest = property->value;
  while (!trim(rest).empty()) {
    const std::string_view entry = take(rest);
    if (!read(entry)) {
      notes.removed.push_back(name + ' ' + std::string(entry));
    }
  }
  set_property(name, "", update);
}

void update_properties(const Item& old, const Item& item, const Clear& clear,
                       Update& update, UpdateNotes& notes) {
  const auto old_value = [&](std::string_view name) {
    const PropertyLine* property = update.find_property(name);
    return property == nullptr ? std::string_view() : property->value;
  };
  const auto time_text = [](const std::optional<Timestamp>& time) {
    return time ? time->text() : "";
  };

  if (item.created != old.created) {
    set_property("CREATED", time_text(item.created), update);
  }
  // A heading without a keyword is a note, with or without the property. If it
  // was one before, it's left as it is.
  const bool marked = old_value("KIND") == "note";
  if (item.kind == Kind::note && !marked &&
      (item.status != Status::none || old.kind == Kind::todo)) {
    set_property("KIND", "note", update);
  } else if (item.kind == Kind::todo && marked) {
    set_property("KIND", "", update);
  }
  if (item.author != old.author) {
    set_property("AUTHOR", item.author.value_or(""), update);
  }
  if (item.summary != old.summary) {
    set_property("SUMMARY", item.summary.value_or(""), update);
  }
  if (clear.needs && item.needs.empty()) {
    clear_list("NEEDS", take_word, Id::parse, update, notes);
  } else if (item.needs != old.needs) {
    set_property("NEEDS",
                 update_list(old_value("NEEDS"), item.needs, take_word,
                             Id::parse, id_text),
                 update);
  }
  if (item.projects != old.projects) {
    set_property("PROJECT",
                 update_list(old_value("PROJECT"), item.projects, take_entry,
                             unquote, quote),
                 update);
  }
  if (clear.files && item.files.empty()) {
    clear_list("FILES", take_entry, FilePath::parse, update, notes);
  } else if (item.files != old.files) {
    set_property("FILES",
                 update_list(old_value("FILES"), item.files, take_entry,
                             FilePath::parse, &FilePath::text),
                 update);
  }
  if (item.last_repeat != old.last_repeat) {
    set_property("LAST_REPEAT", time_text(item.last_repeat), update);
  }
}

// Removes the letters and digits that `text` starts with and returns them.
std::string_view take_id_characters(std::string_view& text) {
  const auto end = std::ranges::find_if_not(text, [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z');
  });
  const std::string_view word =
      text.substr(0, static_cast<std::size_t>(end - text.begin()));
  text.remove_prefix(word.size());
  return word;
}

// Whether `text` is `old` with nothing changed but mentions written as full
// IDs: #A4K or #a4k as #A4K7QZ2M. True if they're equal. An ID has no newline
// in it, so both then have the same number of lines.
bool only_expands_mentions(std::string_view old, std::string_view text) {
  while (!old.empty() && !text.empty()) {
    if (old.front() != text.front()) {
      return false;
    }
    const bool mention = old.front() == '#';
    old.remove_prefix(1);
    text.remove_prefix(1);
    if (!mention) {
      continue;
    }
    const std::string_view handle = take_id_characters(old);
    const std::string_view full = take_id_characters(text);
    if (handle != full &&
        (handle.size() < Id::min_handle_length || !Id::parse(full) ||
         !equal_ignoring_case(handle, full.substr(0, handle.size())))) {
      return false;
    }
  }
  return old.empty() && text.empty();
}

// Puts each line of `text` where the old one is, at `indexes`. For text that
// passes only_expands_mentions(), so there are as many lines as before.
void replace_lines(std::span<const std::size_t> indexes, std::string_view text,
                   Update& update) {
  const std::vector<std::string_view> lines = split_lines(text);
  for (std::size_t i = 0; i < lines.size(); ++i) {
    update.lines[indexes[i]] = lines[i];
  }
}

// The entries that `log` has in front of the `old` ones. Nothing if an old one
// is gone or changed, or if the last new one would run into it.
std::optional<std::string_view> new_log_entries(std::string_view old,
                                                std::string_view log) {
  if (!log.ends_with(old)) {
    return std::nullopt;
  }
  const std::string_view entries = log.substr(0, log.size() - old.size());
  if (!entries.empty() && !old.empty() && !entries.ends_with('\n')) {
    return std::nullopt;
  }
  return entries;
}

// At the top of the first :LOGBOOK: drawer, like org, or in a new one right
// below the property drawer. Entries outside a drawer stay there: one can hold
// an :END: line, which would end a drawer put around it.
//
// Call this after update_properties(): in a property drawer without :END:, a
// new property goes below the same line, and must come first.
void add_log_entries(const ParsedItem& old, std::string_view entries,
                     Update& update) {
  if (old.log_drawer) {
    const std::size_t drawer = *old.log_drawer;
    update.insert_text_below(drawer, entries,
                             leading_blanks(update.old_lines[drawer]));
    return;
  }
  const std::size_t above = update.head.drawer.end - 1;
  update.insert_below(above, ":LOGBOOK:");
  update.insert_text_below(above, entries, update.indentation);
  update.insert_below(above, ":END:");
}

// Call this after update_properties() and add_log_entries(): what they add can
// go below the same line, and must come first.
void replace_description(const ParsedItem& old, const Item& item,
                         Update& update) {
  for (const std::size_t i : old.description_lines) {
    update.lines[i].clear();
  }
  // There's always a line above: the item has at least a heading.
  update.insert_text_below(old.body - 1, item.description);
}

// Whether `comments` are the `old` ones, apart from expanded mentions, with or
// without new ones after them.
bool keeps_comments(const std::vector<Comment>& old,
                    const std::vector<Comment>& comments) {
  return old.size() <= comments.size() &&
         std::equal(old.begin(), old.end(), comments.begin(),
                    [](const Comment& before, const Comment& after) {
                      return before.time == after.time &&
                             before.author == after.author &&
                             only_expands_mentions(before.body, after.body);
                    });
}

// For comments that pass keeps_comments().
void expand_comments(const ParsedItem& old, std::span<const Comment> comments,
                     Update& update) {
  std::string bodies; // only the last can lack a newline, at the file's end
  for (const Comment& comment : comments) {
    bodies += comment.body;
  }
  replace_lines(old.comment_lines, bodies, update);
}

// Call this after replace_description(): in a file without comments, both can
// go below the same line, and the description must come first.
void add_comments(const ParsedItem& old, std::span<const Comment> comments,
                  Update& update) {
  const std::size_t above = old.comments_end.value_or(update.lines.size()) - 1;
  if (!old.comments_end) {
    update.insert_text_below(above, comments_heading);
  }
  for (const Comment& comment : comments) {
    update.insert_text_below(above, comment_heading(comment));
    update.insert_text_below(above, comment.body);
  }
}

} // namespace

std::string write_item(const Item& item) {
  std::string text = "#+TODO: TODO | DONE DROPPED\n";
  text += heading_line(item);
  text += planning_line(item);
  text += property_drawer(item);
  if (!item.logbook.empty()) {
    text += ":LOGBOOK:\n" + whole_lines(item.logbook) + ":END:\n";
  }
  text += whole_lines(item.description);
  if (!item.comments.empty()) {
    text += std::string(comments_heading) + '\n';
  }
  for (const Comment& comment : item.comments) {
    text += comment_heading(comment) + '\n' + whole_lines(comment.body);
  }
  return text;
}

std::optional<std::string> update_item(std::string_view text, const Item& item,
                                       const Clear& clear, UpdateNotes* notes) {
  const ParsedItem parsed = parse_item(text, item.id);
  const std::optional<Item>& old = parsed.item;
  const std::vector<std::string_view> old_lines = split_lines(text);
  const std::optional<Head> head = find_head(old_lines);
  if (!old || !head || !keeps_comments(old->comments, item.comments)) {
    return std::nullopt;
  }
  const std::optional<std::string_view> log_entries =
      new_log_entries(old->logbook, item.logbook);
  if (!log_entries) {
    return std::nullopt;
  }
  const bool expand = only_expands_mentions(old->description, item.description);
  const std::span comments(item.comments);
  const std::span old_comments = comments.first(old->comments.size());
  const std::span new_comments = comments.subspan(old->comments.size());
  // The lines from a second top-level heading on are probably another item.
  // Replacing the description would delete it, and a comment below its heading
  // would become part of it.
  const auto second_heading =
      std::ranges::find_if(parsed.description_lines, [&](std::size_t i) {
        return heading_level(old_lines[i]) == 1;
      });
  if (second_heading != parsed.description_lines.end() &&
      (!expand ||
       (!new_comments.empty() &&
        *second_heading < parsed.comments_end.value_or(old_lines.size())))) {
    return std::nullopt;
  }
  const std::string_view heading = old_lines[head->heading];
  const std::string_view drawer = old_lines[head->drawer_line];
  Update update{.old_lines = old_lines,
                .head = *head,
                .lines = {old_lines.begin(), old_lines.end()},
                .added = std::vector<std::string>(old_lines.size()),
                .newline = heading.ends_with("\r\n") ? "\r\n" : "\n",
                .indentation = std::string(leading_blanks(drawer))};
  update_heading(*old, item, update);
  UpdateNotes noted;
  update_planning(*old, item, clear, update, noted);
  update_properties(*old, item, clear, update, noted);
  if (!log_entries->empty()) {
    add_log_entries(parsed, *log_entries, update);
  }
  // After what goes below the same line but above the description.
  update.insert_text_below(parsed.body - 1, noted.moved);
  if (notes != nullptr) {
    *notes = std::move(noted);
  }
  if (expand) {
    replace_lines(parsed.description_lines, item.description, update);
  } else {
    replace_description(parsed, item, update);
  }
  expand_comments(parsed, old_comments, update);
  if (!new_comments.empty()) {
    add_comments(parsed, new_comments, update);
  }
  return update.text();
}

} // namespace jumpring
