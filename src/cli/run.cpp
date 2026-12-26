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

Output call(Context& context, std::span<const Command> commands) {
  const std::span<const std::string> args = context.invocation.args;
  if (args.empty()) {
    return overview(context);
  }
  const auto command =
      std::ranges::find(commands, args.front(), &Command::name);
  if (command == commands.end()) {
    throw JrError("unknown command " + args.front() + known_commands(commands),
                  ExitCode::invalid);
  }
  return command->handler(context, parse_args(args.subspan(1), command->flags));
}

Output dispatch(Context& context, std::span<const Command> commands) {
  Output output = call(context, commands);
  output.err.insert(0, context.notices);
  return output;
}

Output failure(const Context& context, const std::exception& error,
               ExitCode code) {
  return {.err = context.notices + "error: " + error.what() + "\n",
          .exit_code = code};
}

} // namespace

Output run(const Invocation& invocation) {
  const std::array commands = {add_command(), ls_command(), ready_command(),
                               show_command()};
  return run(invocation, commands);
}

Output run(const Invocation& invocation, std::span<const Command> commands) {
  Context context{.invocation = invocation};
  try {
    return dispatch(context, commands);
  } catch (const JrError& error) {
    return failure(context, error, error.code());
  } catch (const std::exception& error) {
    return failure(context, error, ExitCode::failed);
  }
}

} // namespace jumpring
