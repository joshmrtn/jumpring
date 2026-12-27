#pragma once

#include "core/file_path.hpp"
#include "core/id.hpp"
#include "core/timestamp.hpp"

#include <optional>
#include <string>
#include <vector>

namespace jumpring {

// The heading keyword.
enum class Status { none, todo, done, dropped };

enum class Kind { todo, note };

struct Comment {
  Timestamp time;
  std::optional<std::string> author = {};
  std::string body = {}; // raw text, line endings included

  friend bool operator==(const Comment&, const Comment&) = default;
};

struct Property {
  std::string name;
  std::string value;

  friend bool operator==(const Property&, const Property&) = default;
};

// One item file.
struct Item {
  Id id;
  std::string title = {};
  Status status = Status::none;
  Kind kind = Kind::note;
  std::optional<int> priority = {};   // 1 to 3, for [#A] to [#C]
  std::vector<std::string> tags = {}; // without the colons
  std::optional<Timestamp> scheduled = {};
  std::optional<Timestamp> deadline = {};
  std::optional<Timestamp> closed = {};
  std::optional<Timestamp> created = {};
  std::optional<Timestamp> last_repeat = {};
  std::optional<std::string> author = {};
  std::optional<std::string> summary = {};
  std::vector<Id> needs = {};
  std::vector<std::string> projects = {};
  std::vector<FilePath> files = {};
  // Properties jr doesn't know, and repeats of ones it does, in file order.
  std::vector<Property> other_properties = {};
  // Raw text of the log entries, line endings included: the lines inside
  // :LOGBOOK:, and entries that org wrote right below the properties. Those in
  // the first drawer come first, even if there are others above it: org adds
  // new ones at the top of that drawer.
  std::string logbook = {};
  // Raw text, line endings included. Holds the user's own subheadings.
  std::string description = {};
  std::vector<Comment> comments = {};

  friend bool operator==(const Item&, const Item&) = default;
};

// Not done or dropped: a TODO that's left to do, or a note.
inline bool is_open(const Item& item) {
  return item.status == Status::todo || item.status == Status::none;
}

// Whether org moves the item's date when it's done, and leaves it a TODO. As in
// org, a date in [...] or with a repeater of 0 doesn't repeat.
inline bool repeats(const Item& item) {
  const auto moves = [](const std::optional<Timestamp>& time) {
    return time && time->active && time->repeater &&
           time->repeater->every.n != 0;
  };
  return moves(item.scheduled) || moves(item.deadline);
}

} // namespace jumpring
