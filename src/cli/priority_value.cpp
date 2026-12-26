#include "cli/priority_value.hpp"

#include "cli/args.hpp"
#include "core/error.hpp"

#include <optional>
#include <string>

namespace jumpring {

std::optional<int> priority_value(const Args& args) {
  const std::optional<std::string> text = args.value("-p");
  if (!text) {
    return std::nullopt;
  }
  if (*text != "1" && *text != "2" && *text != "3") {
    throw JrError("-p must be 1, 2 or 3 (1 is the highest)", ExitCode::invalid);
  }
  return text->front() - '0';
}

} // namespace jumpring
