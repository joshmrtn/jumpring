#include "cli/one_line.hpp"

#include "core/error.hpp"
#include "core/org_lines.hpp"

namespace jumpring {

std::string one_line(std::string_view text, const std::string& what) {
  text = trim(text);
  if (text.empty()) {
    throw JrError(what + " is empty", ExitCode::invalid);
  }
  if (text.find_first_of("\r\n") != std::string_view::npos) {
    throw JrError(what + " must be one line", ExitCode::invalid);
  }
  return std::string(text);
}

} // namespace jumpring
