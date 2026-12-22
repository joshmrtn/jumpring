#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

// Helpers for reading org text line by line.
namespace jumpring {

inline constexpr std::string_view blanks = " \t\r\n";

// Each line keeps its newline, so joining lines gives back the exact text.
// The views point into `text`.
std::vector<std::string_view> split_lines(std::string_view text);

std::string_view trim_left(std::string_view text);
std::string_view trim(std::string_view text);

// Removes the first word from `text` and returns it; empty at the end.
std::string_view take_word(std::string_view& text);

// ASCII only, like org's own names for drawers and properties.
bool equal_ignoring_case(std::string_view a, std::string_view b);

// The number of stars if the line is a heading, else 0.
std::size_t heading_level(std::string_view line);

} // namespace jumpring
