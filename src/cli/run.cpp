#include "cli/run.hpp"

#include "cli/commands.hpp"

#include <algorithm>
#include <array>
#include <exception>

namespace jumpring {

namespace {

// Ends the message of an error about the command's name.
std::string known_commands(std::span<const Command> commands) {
  if (commands.empty()) {
    return " (there are none yet)";
  }
  std::string text;
  for (const Command& command : commands) {
    text += text.empty() ? " (known: " : ", ";
    text += command.name;
  }
  return text + ")";
}

Output dispatch(const Invocation& invocation,
                std::span<const Command> commands) {
  const std::span<const std::string> args = invocation.args;
  if (args.empty()) {
    throw JrError("no command given" + known_commands(commands),
                  ExitCode::invalid);
  }
  const auto command =
      std::ranges::find(commands, args.front(), &Command::name);
  if (command == commands.end()) {
    throw JrError("unknown command " + args.front() + known_commands(commands),
                  ExitCode::invalid);
  }
  Context context{.invocation = invocation};
  return command->handler(context, parse_args(args.subspan(1), command->flags));
}

Output failure(const std::exception& error, ExitCode code) {
  return {.err = std::string("error: ") + error.what() + "\n",
          .exit_code = code};
}

} // namespace

Output run(const Invocation& invocation) {
  const std::array commands = {add_command(), show_command()};
  return run(invocation, commands);
}

Output run(const Invocation& invocation, std::span<const Command> commands) {
  try {
    return dispatch(invocation, commands);
  } catch (const JrError& error) {
    return failure(error, error.code());
  } catch (const std::exception& error) {
    return failure(error, ExitCode::failed);
  }
}

} // namespace jumpring
