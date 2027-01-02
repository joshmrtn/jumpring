#include "cli/run.hpp"

#include "cli/commands.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace jumpring {

namespace {

// Ends the message of an error about the command's name.
std::string known_commands(std::span<const Command> commands) {
  std::string text = " (known: ";
  for (const Command& command : commands) {
    if (command.listed) {
      text += command.name;
      text += ", ";
    }
  }
  return text + "help)";
}

bool is_help_flag(std::string_view arg) {
  return arg == "--help" || arg == "-h";
}

// What jr is asked to explain: a command's name, or "help" for all of them.
// Null if it isn't asked for help.
std::optional<std::string_view> help_topic(std::span<const std::string> args) {
  const auto is_help = [](std::string_view arg) {
    return arg == "help" || is_help_flag(arg);
  };
  if (is_help(args.front())) {
    return args.size() == 1 || is_help(args[1]) ? "help"
                                                : std::string_view(args[1]);
  }
  // Not if there's more: in "jr add Title -s --help", it's the summary.
  if (args.size() == 2 && is_help_flag(args.back())) {
    return args.front();
  }
  return std::nullopt;
}

const Command& find_command(std::span<const Command> commands,
                            std::string_view name) {
  const auto command = std::ranges::find(commands, name, &Command::name);
  if (command == commands.end()) {
    throw JrError("unknown command " + std::string(name) +
                      known_commands(commands),
                  ExitCode::invalid);
  }
  return *command;
}

Output call(Context& context) {
  const std::span<const Command> commands = context.commands;
  const std::span<const std::string> args = context.invocation.args;
  if (args.empty()) {
    return overview(context);
  }
  if (args.front() == "--version") {
    return {.out = "jumpring " + context.invocation.version + "\n"};
  }
  if (const auto topic = help_topic(args)) {
    return {.out = *topic == "help"
                       ? help_text(commands)
                       : help_text(find_command(commands, *topic))};
  }
  const Command& command = find_command(commands, args.front());
  return command.handler(context, parse_args(args.subspan(1), command.flags));
}

Output dispatch(Context& context) {
  Output output = call(context);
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
  const std::array commands = {
      add_command(),   ls_command(),   ready_command(),  find_command(),
      about_command(), show_command(), edit_command(),   comment_command(),
      done_command(),  drop_command(), reopen_command(), dep_command(),
      check_command(), hook_command()};
  return run(invocation, commands);
}

Output run(const Invocation& invocation, std::span<const Command> commands) {
  Context context{.invocation = invocation, .commands = commands};
  try {
    return dispatch(context);
  } catch (const JrError& error) {
    return failure(context, error, error.code());
  } catch (const std::exception& error) {
    return failure(context, error, ExitCode::failed);
  }
}

} // namespace jumpring
