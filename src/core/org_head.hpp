#pragma once

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

// Finds the parts of an item's head: its heading, planning line and property
// drawer. Reading and writing share this, so that a changed value goes where
// the old one was read from. All views point into the text the lines are from.
namespace jumpring {

// * TODO [#B] Title :tag:tag:
struct Heading {
  std::string_view keyword = {};  // TODO, DONE or DROPPED
  std::string_view priority = {}; // [#A] to [#Z], as in org
  std::string_view title = {};
  std::string_view tags = {}; // :tag:tag:
  std::string_view tail = {}; // all that follows the title, blanks included
};

Heading split_heading(std::string_view line);

// SCHEDULED: <...>
struct PlanningField {
  std::string_view name;      // without the colon
  std::string_view value;     // a timestamp, or all the text if it isn't one
  std::string_view range_end; // --<...> right after the timestamp
  std::string_view extra;     // any other text up to the next field
  std::string_view text;      // all of the field, from its name to the next
};

bool is_planning_line(std::string_view line);

// The fields of a planning line, in file order.
std::vector<PlanningField> split_planning(std::string_view line);

// :NAME: value
struct PropertyLine {
  std::string_view name;
  std::string_view value;
  std::size_t line = 0; // index into the file's lines
};

struct Drawer {
  std::vector<PropertyLine> properties = {};
  std::vector<std::size_t> bad_lines = {}; // the ones that aren't properties
  bool closed = false;                     // whether it has an :END:
  std::size_t end = 0;                     // the line after the drawer
};

struct Head {
  std::size_t heading = 0; // the line of the item's own heading
  // The line of :PROPERTIES:. Those between it and the heading are planning
  // lines, and second headings that a union merge left there.
  std::size_t drawer_line = 0;
  Drawer drawer = {}; // empty if there is none
};

// Nothing without a top-level heading.
std::optional<Head> find_head(const std::vector<std::string_view>& lines);

} // namespace jumpring
