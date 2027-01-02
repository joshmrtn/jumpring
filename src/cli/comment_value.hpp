#pragma once

#include "cli/args.hpp"
#include "cli/run.hpp"
#include "core/item.hpp"

#include <optional>
#include <string>

namespace jumpring {

// The comment that -c gives, or nothing without the flag. For "-" it reads
// stdin, so call this before taking the lock. Throws JrError if it's empty.
std::optional<std::string> comment_value(const Invocation& invocation,
                                         const Args& args);

// Adds a comment to the item, with the time and the author. `text` is from
// long_text().
void add_comment(Item& item, const Invocation& invocation, std::string text);

} // namespace jumpring
