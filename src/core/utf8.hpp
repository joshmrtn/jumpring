#pragma once

#include <string>
#include <string_view>

namespace jumpring {

// `text` with U+FFFD, the replacement character, for every byte that isn't part
// of a valid UTF-8 character. A file that was edited by hand can have such
// bytes.
std::string replace_invalid_utf8(std::string_view text);

} // namespace jumpring
