#pragma once

#include <string>
#include <string_view>

namespace jumpring {

// `text` as a JSON string, with the quotes around it. The result is always
// valid JSON: quotes, backslashes and control characters are escaped, and
// invalid UTF-8 becomes U+FFFD. Other characters, such as é, stay as they are.
std::string json_string(std::string_view text);

} // namespace jumpring
