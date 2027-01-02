#pragma once

#include <cstdint>
#include <string_view>

namespace jumpring {

// A number that stands for `text`: the same for the same bytes, on every
// machine and in every version of jr, and almost surely another one for any
// other text. Unlike std::hash, which may differ per compiler or even per run,
// it can be kept in a file.
//
// Only for noticing changes. Someone who wants to can easily make two texts
// with the same hash.
std::uint64_t content_hash(std::string_view text);

} // namespace jumpring
