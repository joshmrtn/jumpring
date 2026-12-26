#pragma once

#include "cli/args.hpp"

#include <optional>

namespace jumpring {

// The priority that -p gives, 1 to 3, or nothing if it wasn't given. Throws
// JrError for any other value.
std::optional<int> priority_value(const Args& args);

} // namespace jumpring
