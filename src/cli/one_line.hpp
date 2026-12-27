#pragma once

#include <string>
#include <string_view>

namespace jumpring {

// `text` from the command line, without the blanks around it. Throws JrError if
// nothing is left, or if it has more than one line: it goes on one line of the
// item's file. `what` names the text in the message.
std::string one_line(std::string_view text, const std::string& what);

} // namespace jumpring
