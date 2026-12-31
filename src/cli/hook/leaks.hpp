#pragma once

#include "cli/hook/translator.hpp"
#include "cli/run.hpp"

namespace jumpring {

// Denies a before_write event if the new text gives away items to whoever can
// read the file: one in a git repo, unless it's in the store, or the repo is a
// private project's. `there` is the invocation with the agent's directory.
//
// Leaks that the old text has too are let through. Else an agent couldn't
// change a line that has one, not even to remove another.
HookAnswer check_write(const Invocation& there, const HookEvent& event);

} // namespace jumpring
