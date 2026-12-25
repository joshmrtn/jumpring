#include "cli/long_text.hpp"

#include "core/error.hpp"
#include "core/org_lines.hpp"

namespace jumpring {

std::string long_text(const Invocation& invocation, std::string_view value,
                      const std::string& what) {
  const std::string input =
      value == "-" ? invocation.read_stdin() : std::string(value);

  std::string_view text = input;
  // Some Windows programs put this in front of text they pipe.
  constexpr std::string_view byte_order_mark = "\xEF\xBB\xBF";
  if (text.starts_with(byte_order_mark)) {
    text.remove_prefix(byte_order_mark.size());
  }

  std::string result;
  std::string blank_lines; // added only if more text follows
  for (std::string_view line : split_lines(text)) {
    if (trim(line).empty()) {
      blank_lines += '\n';
      continue;
    }
    line = line.substr(0, line.find_last_not_of("\r\n") + 1);
    if (!result.empty()) {
      result += blank_lines;
    }
    blank_lines.clear();
    if (heading_level(line) > 0) {
      result += ' ';
    }
    result += line;
    result += '\n';
  }
  if (result.empty()) {
    throw JrError(what + " is empty", ExitCode::invalid);
  }
  return result;
}

} // namespace jumpring
