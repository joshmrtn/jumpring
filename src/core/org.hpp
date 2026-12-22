#pragma once

#include "core/finding.hpp"
#include "core/item.hpp"

#include <optional>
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

} // namespace jumpring
