#pragma once

#include "core/id.hpp"

#include <optional>
#include <string>

namespace jumpring {

// Only errors can refuse a write, and only if the write adds them.
enum class Severity { error, warning, note };

// One problem in the store: what's wrong and how to fix it.
struct Finding {
  Severity severity = Severity::error;
  // Identifies the problem when findings are compared before and after a
  // write, so it never contains line numbers or message wording.
  std::string key;
  std::optional<Id> item = {}; // empty when the file's ID can't be read
  std::string message;
  std::string fix;
};

} // namespace jumpring
