#pragma once

#include "core/finding.hpp"
#include "core/item.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

struct ParsedItem {
  // Empty when the file can't be read as an item: it has no top-level
  // heading or no valid JR_ID. The findings then say why.
  std::optional<Item> item = {};
  std::vector<Finding> findings = {};
  // Where the description is, for update_item(): the line below the log
  // entries, where a new one goes, and the lines (from 0) of the current one.
  // Those can be in several places: it goes on below the comments.
  std::size_t body = 0;
  std::vector<std::size_t> description_lines = {};
};

// Reads one item file. A value that can't be read (a broken date, say) is
// left out of the item and reported. Structural damage (a second top-level
// heading, a broken property drawer) is reported and read as far as possible.
ParsedItem parse_item(std::string_view text);

// The item as a new file in canonical form. Values that go on one line must
// not contain a newline; the logbook, description and comment bodies are org
// text already, written as they are.
//
// Not every item reads back the same. A title can look like a keyword or tags
// ("TODO conventions"), and a description can start like a log entry. Before
// saving a new file, check that parse_item() returns the same item.
std::string write_item(const Item& item);

// `text`, an existing item file, changed to hold the values of `item`. Only
// the lines of values that differ are replaced, inserted or removed. A list
// entry that can't be read stays when its list changes. Nothing if `text`
// doesn't read as an item with the same ID.
//
// Covers the heading, the planning line, jr's own properties and the
// description. Changes to the rest of the item (tags, other properties,
// logbook, comments) are not written.
//
// A description in which only mentions changed, from #A48 to the full
// #A48K7QZ2, is updated in place: every other character stays as it is.
//
// After any other change, it's replaced as a whole, all of it above the
// comments. It gets the file's line endings, and a newline at the end. Nothing
// is returned if the old one contains a second top-level heading: that's
// probably another item, left there by a bad merge, and would be lost.
//
// Before saving, check that the result:
// - reads back as `item`, apart from those line endings. A description can be
//   taken for something else: its first lines for properties if the drawer has
//   no :END:, or for part of a log note above them if they're indented.
// - has no new findings. A description line like "* one" reads back fine, but
//   is a second top-level heading.
std::optional<std::string> update_item(std::string_view text, const Item& item);

} // namespace jumpring
