#pragma once

#include "cli/run.hpp"

// jumpring's own commands. Each has its own file, named after it, and goes in
// the table in run.cpp.
namespace jumpring {

Command add_command();
Command ls_command();
Command ready_command();
Command show_command();

} // namespace jumpring
