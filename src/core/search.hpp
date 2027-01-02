#pragma once

#include "core/item.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

// What jr find looks for: items that have every term somewhere in their title,
// summary, description or comments. A term can be in the middle of a word.
// Ignores the case of ASCII letters. Any run of blanks is the same as one
// space, so a phrase is also found where the text has a line break in it.
class Search {
public:
  // A term is a word or a phrase. Blanks around it don't count.
  explicit Search(const std::vector<std::string>& terms);

  // `item` must be a whole one: the index leaves out descriptions and comments.
  [[nodiscard]] bool matches(const Item& item) const;

private:
  std::vector<std::string>
      terms_; // simplified, like the text they're sought in
};

} // namespace jumpring
