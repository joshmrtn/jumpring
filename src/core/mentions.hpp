#pragma once

#include "core/id.hpp"
#include "core/prefix_table.hpp"

#include <cstddef>
#include <span>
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

// A place in a text that gives away an item.
struct Leak {
  std::size_t position = 0;  // in bytes
  std::string_view text;     // as it was typed, with the # if there is one
  std::span<const Id> items; // what it can stand for: at least one
};

// Every reference to an item in `ids`, in order, for text that others can read.
// Any kind of text: usually it's code, or a commit message. The leaks point
// into `text` and `ids`.
//
// Much stricter than find_mentions(), since a missed leak is worse than a false
// alarm. Nothing is left out for being code, a link or part of a word:
// - a full ID counts anywhere, in either case, with or without a #;
// - a # and a shorter handle count whatever is before the #, as in fix#A4K and
//   url(#A4K). The handle ends at the first character that isn't an ASCII
//   letter or digit, so #A4K_old counts, but #A4Kold is another handle.
//
// Only what starts_like_color() is left out, unless it's a full ID.
std::vector<Leak> find_leaks(std::string_view text, const PrefixTable& ids);

} // namespace jumpring
