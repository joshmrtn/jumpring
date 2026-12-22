#pragma once

#include "core/finding.hpp"
#include "core/item.hpp"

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

} // namespace jumpring
