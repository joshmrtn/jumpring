#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace jumpring {

// `text` with U+FFFD, the replacement character, for every byte that isn't part
// of a valid UTF-8 character. A file that was edited by hand can have such
// bytes.
std::string replace_invalid_utf8(std::string_view text);

// `text` if it has at most `max` characters. Otherwise its start, with "…" as
// the last of `max` characters. `max` is at least 1. An invalid byte counts as
// one character, and stays.
std::string shorten_utf8(std::string_view text, std::size_t max);

} // namespace jumpring
