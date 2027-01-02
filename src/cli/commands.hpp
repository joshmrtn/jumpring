#pragma once

#include "cli/run.hpp"

#include <cstddef>
#include <span>
#include <string>

// jumpring's own commands. Each has its own file, named after it, and goes in
// the table in run.cpp. Only done, drop and reopen share one: status.cpp.
namespace jumpring {

Command about_command();
Command add_command();
Command check_command();
Command comment_command();
Command dep_command();
Command done_command();
Command drop_command();
Command edit_command();
Command find_command();
Command hook_command();
Command ls_command();
Command ready_command();
Command reopen_command();
Command show_command();

// What jumpring prints without a command: how many open items there are, and
// the first ones to work on.
Output overview(Context& context);

// How many errors and warnings jr check finds in the store. Without what it
// says about the current repo, because that takes git, which is slow.
std::size_t count_problems(const Invocation& invocation);

// What jr help prints: the usage of each command, and what they share.
std::string help_text(std::span<const Command> commands);

// What jr help NAME prints: the usage and details of one command.
std::string help_text(const Command& command);

} // namespace jumpring
