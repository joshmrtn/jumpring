#pragma once

#include "cli/run.hpp"

#include <optional>
#include <string>

namespace jumpring {

// Who runs jr, if JR_AUTHOR says so. Throws JrError if that has several lines.
std::optional<std::string> author(const Invocation& invocation);

} // namespace jumpring
