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
  // heading, or its JR_ID is missing, invalid or not the one in the file's
  // name. There is one finding then, which says why.
  std::optional<Item> item = {};
  std::vector<Finding> findings = {};
  // Where the description is, for update_item(): the line below the log
  // entries, where a new one goes, and the lines (from 0) of the current one.
  // Those can be in several places: it goes on below the comments.
  std::size_t body = 0;
  std::vector<std::size_t> description_lines = {};
  // The line of the first :LOGBOOK:, which org adds new log entries below.
  std::optional<std::size_t> log_drawer = {};
  // The lines of all comment bodies, in order, without the headings.
  std::vector<std::size_t> comment_lines = {};
  // The line below the comments, where update_item() adds a new one. Empty
  // without a Comments heading; if there are several, the last one counts.
  std::optional<std::size_t> comments_end = {};
};

// Reads one item file. `file_id` is the ID in the file's name: findings are
// about that item, even if the text has another ID or none. A value that can't
// be read (a broken date, say) is left out of the item and reported. Structural
// damage (a second top-level heading, a broken property drawer) is reported and
// read as far as possible.
ParsedItem parse_item(std::string_view text, const Id& file_id);

// The item as a new file in canonical form. Values that go on one line must
// not contain a newline; the logbook, description and comment bodies are org
// text already, written as they are.
//
// Not every item reads back the same. A title can look like a keyword or tags
// ("TODO conventions"), and a description can start like a log entry. Before
// saving a new file, check that parse_item() returns the same item.
std::string write_item(const Item& item);

// Values that update_item() removes from the file even if they can't be read.
// The item doesn't have those, so comparing it with the old one doesn't show
// that they should go. Has no effect on a value that the item does have.
struct Clear {
  bool scheduled = false;
  bool deadline = false;
  bool needs = false;
  bool files = false;
};

// What update_item() did to text that isn't a value of the item.
struct UpdateNotes {
  // Lines that are now at the start of the description.
  std::string moved = {};
  // The values that couldn't be read, now gone: "DEADLINE <soon>". Of a date
  // without brackets, that's only the first word: the rest is in `moved`.
  std::vector<std::string> removed = {};
};

// `text`, an existing item file, changed to hold the values of `item`. Only
// the lines of values that differ are replaced, inserted or removed. A list
// entry that can't be read stays when its list changes, unless `clear` has the
// list. Nothing if `text` doesn't read as an item with the same ID.
//
// Covers the heading, the planning line, jr's own properties, the logbook, the
// description and the comments. Changes to the rest of the item (tags, other
// properties) are not written.
//
// A description or comment in which only mentions changed, from #A4K to the
// full #A4K7QZ2M, is updated in place: every other character stays as it is.
//
// After any other change, the description is replaced as a whole, all of it
// above the comments. It gets the file's line endings, and a newline at the
// end. Nothing is returned if the old one contains a second top-level heading:
// that's probably another item, left there by a bad merge, and would be lost.
//
// New comments go below the existing ones, with the file's line endings and a
// newline at the end. Nothing is returned if an existing comment is gone or
// changed in any other way, or if a second top-level heading comes before the
// new one's place: it would end up in the other item.
//
// New log entries go in front of the old ones in `item.logbook`. As in org,
// they're added at the top of the first :LOGBOOK: drawer, indented like it, or
// in a new drawer below the properties. They get the file's line endings, and
// a newline at the end. Nothing is returned if the old log changed in any way.
//
// Text after a date stays on the planning line when the date is removed. If no
// date is left there, or the text would become part of one, it moves to the
// start of the description, a line for each planning line. A line that would be
// more than text there, such as a log entry, starts with "After the date: ".
// `notes` is set to those lines and to what `clear` removed, unless it's null.
//
// Before saving, check that the result:
// - reads back as `item`, with `notes->moved` in front of its description, and
//   apart from those line endings and that indentation.
//   A description can be taken for something else: its first lines for
//   properties if the drawer has no :END:, or for part of a log note above
//   them if they're indented. An :END: line in a log entry ends the drawer.
// - has no new findings. A description line like "* one" reads back fine, but
//   is a second top-level heading. In a comment, it also ends the comment.
std::optional<std::string> update_item(std::string_view text, const Item& item,
                                       const Clear& clear = {},
                                       UpdateNotes* notes = nullptr);

} // namespace jumpring
