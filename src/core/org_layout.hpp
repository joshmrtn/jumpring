#pragma once

#include "core/finding.hpp"
#include "core/org.hpp"

#include <string_view>
#include <vector>

namespace jumpring {

// Cosmetic notes on how an item file is written: all of this is read fine, but
// jr would have written it differently.
// - A note without :KIND: note. Once it's dropped by hand, it's a TODO.
// - Text below the comments, which should come last.
// - Any other line that write_item() wouldn't write, apart from line endings
//   and the order of the properties and of the dates: update_item() adds new
//   ones at the end. Only the first such line: an indented file has nothing but
//   those.
//
// `parsed` is what parse_item() made of `text`. If that has findings, this
// returns nothing: a damaged file never has the right layout.
std::vector<Finding> layout_notes(std::string_view text,
                                  const ParsedItem& parsed);

} // namespace jumpring
