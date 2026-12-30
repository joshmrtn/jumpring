#include "cli/author.hpp"

#include "cli/one_line.hpp"
#include "core/org_lines.hpp"

namespace jumpring {

std::optional<std::string> author(const Invocation& invocation) {
  const auto name = invocation.env.find("JR_AUTHOR");
  if (name == invocation.env.end() || trim(name->second).empty()) {
    return std::nullopt;
  }
  return one_line(name->second, "JR_AUTHOR");
}

} // namespace jumpring
