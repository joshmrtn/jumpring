#include "core/file_path.hpp"
#include "core/item.hpp"
#include "core/org.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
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

// * TODO [#B] Title :tag:tag:
std::string heading_line(const Item& item) {
  std::string line = "*";
  if (item.status != Status::none) {
    line += ' ' + std::string(keyword(item.status));
  }
  if (item.priority) {
    line += " [#";
    line += static_cast<char>('A' + *item.priority - 1);
    line += ']';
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

// Values line up as Emacs aligns them (org-property-format, "%-10s %s").
std::string property_line(std::string_view name, std::string_view value) {
  constexpr std::size_t name_width = 10;
  std::string line = ':' + std::string(name) + ':';
  if (!value.empty()) {
    if (line.size() < name_width) {
      line.resize(name_width, ' ');
    }
    line += ' ' + std::string(value);
  }
  return line + '\n';
}

// The entries as text, separated by spaces.
template <typename Entry, typename ToText>
std::string join(const std::vector<Entry>& entries, ToText to_text) {
  std::string result;
  for (const Entry& entry : entries) {
    result += result.empty() ? "" : " ";
    result += to_text(entry);
  }
  return result;
}

std::string property_drawer(const Item& item) {
  std::string drawer = ":PROPERTIES:\n";
  // Leaves out what the item doesn't have.
  const auto add = [&](std::string_view name, std::string_view value) {
    if (!value.empty()) {
      drawer += property_line(name, value);
    }
  };
  add("JR_ID", item.id.text());
  add("CREATED", item.created ? item.created->text() : "");
  add("KIND", item.kind == Kind::note ? "note" : "");
  add("AUTHOR", item.author.value_or(""));
  add("SUMMARY", item.summary.value_or(""));
  add("NEEDS",
      join(item.needs, [](const Id& id) { return std::string(id.text()); }));
  add("PROJECT", join(item.projects, quote));
  add("FILES",
      join(item.files, [](const FilePath& path) { return path.text(); }));
  add("LAST_REPEAT", item.last_repeat ? item.last_repeat->text() : "");
  for (const Property& property : item.other_properties) {
    drawer += property_line(property.name, property.value); // even if empty
  }
  return drawer + ":END:\n";
}

// Raw text, with a newline at the end so that the next part starts a line.
std::string whole_lines(const std::string& text) {
  return text.empty() || text.ends_with('\n') ? text : text + '\n';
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
    text += "** Comments\n";
  }
  for (const Comment& comment : item.comments) {
    text += "*** " + comment.time.text();
    text += comment.author ? ' ' + *comment.author : "";
    text += '\n' + whole_lines(comment.body);
  }
  return text;
}

} // namespace jumpring
