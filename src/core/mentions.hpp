#pragma once

#include "core/prefix_table.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

// A # and 3 to 8 characters that could be the start of an ID, such as #A4K.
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
// - a # inside a word, as in C#, file:notes.org::#perf and url(#perf). Only
//   opening brackets, quotes and * can come between a space and the #;
// - what starts_like_color(), such as #FFF or #142: jr makes no such IDs.
//
// This finds code where org does in ordinary text, but it isn't a full org
// parser. It doesn't know rare kinds of code, such as src_c{...}, @@html:...@@
// and #+HTML: lines, and if a = or ~ or a block is never closed, it can end the
// text around that later than org.
std::vector<Mention> find_mentions(std::string_view text);

struct ExpandedMentions {
  std::string text = {};
  // The mentions below point into the text that was given, not the new one.
  // Only those shorter than a full ID:
  std::vector<Mention> expanded = {};
  // Those that stand for no ID, or for several:
  std::vector<Mention> unresolved = {};
};

// `text` with each mention that stands for exactly one ID in `ids` written as
// that full ID: #A4K or #a4k as #A4K7QZ2M. Nothing else in the text changes.
ExpandedMentions expand_mentions(std::string_view text, const PrefixTable& ids);

} // namespace jumpring
