#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace jumpring {

// A # and 3 to 8 characters that could be the start of an ID, such as #A48.
// Whether there is such an item is up to the caller.
struct Mention {
  std::size_t position = 0; // of the #, in bytes
  std::string_view handle;  // without the #, as it was typed
};

// The mentions in the org text of a description or a comment, in order. The
// handles point into `text`.
//
// Left out, since they mean something else:
// - org code: =...= and ~...~, source, example and export blocks, and lines
//   that start with a colon and a space. A block without its end line is
//   ordinary text;
// - the target of a link in [[...]], and web addresses;
// - a # right after a letter, digit, _, /, & or another #, as in C# and &#xAB;
// - what starts with 3 digits, such as #142: generate() makes no such ID, so
//   it's an issue number.
//
// This finds code where org does in ordinary text, but it isn't a full org
// parser. It doesn't know rare kinds of code, such as src_c{...}, @@html:...@@
// and #+HTML: lines, and if a = or ~ or a block is never closed, it can end the
// text around that later than org.
std::vector<Mention> find_mentions(std::string_view text);

} // namespace jumpring
