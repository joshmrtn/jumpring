#pragma once

#include "core/mentions.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"

#include <span>
#include <string>
#include <string_view>

namespace jumpring {

// What to tell the writer of a text that gives away items: a line for each
// place and item, such as "notes.txt:3: #A4K -> A4K TODO Fix the login page",
// and then what to do about it.
//
// `leaks` is from find_leaks(), for `text` and `ids`: all of them, or some, in
// the same order. `name` is the text's file; if it's empty, a line starts with
// "line 3: " instead.
std::string leak_report(std::string_view name, std::string_view text,
                        std::span<const Leak> leaks, const Snapshot& snapshot,
                        const PrefixTable& ids);

} // namespace jumpring
