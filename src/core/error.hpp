#pragma once

#include <stdexcept>
#include <string>

namespace jumpring {

// What jumpring exits with. Scripts and agents rely on these: never change the
// meaning of a number, only add new ones.
enum class ExitCode {
  success = 0,
  invalid = 1, // a usage error, or a change that breaks the rules
  ambiguous_id = 2,
  not_found = 3,
  busy = 4,   // someone else is changing the store: trying again can work
  failed = 5, // anything else, such as a full disk
};

// A failure that ends the command. The message is for the user.
class JrError : public std::runtime_error {
public:
  JrError(const std::string& message, ExitCode code)
      : std::runtime_error(message), code_(code) {}

  [[nodiscard]] ExitCode code() const { return code_; }

private:
  ExitCode code_;
};

} // namespace jumpring
