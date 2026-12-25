#pragma once

#include "cli/run.hpp"

#include <string>
#include <string_view>

namespace jumpring {

// Text of any number of lines from the command line, as org text for an item's
// file. If `value` is "-", the text is read from stdin, which can take long, so
// call this before taking the lock.
//
// Lines end in \n, the last one too, and blank lines around the text are left
// out. A line that would be a heading gets a space in front. Everything else
// stays as it is. Throws JrError if nothing is left; `what` names the text in
// the message.
std::string long_text(const Invocation& invocation, std::string_view value,
                      const std::string& what);

} // namespace jumpring
