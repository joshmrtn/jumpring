#pragma once

#include "cli/run.hpp"

// jumpring's own commands. Each has its own file, named after it, and goes in
// the table in run.cpp.
namespace jumpring {

Command add_command();
Command ls_command();
Command ready_command();
Command show_command();

// What jumpring prints without a command: how many open items there are, and
// the first ones to work on.
Output overview(Context& context);

} // namespace jumpring
