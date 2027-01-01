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

// Denies a before_command event if the command names items and could show them
// to others: a git commit or tag, by the same rules as a write to the repo it's
// run in, or anything with gh, which can post to any repo.
//
// The whole command counts, not just the part with the message: finding that
// would take a parser for each shell. With gh, so does the text in the files
// that the command names. Not for a commit: the git hook sees its message.
HookAnswer check_command(const Invocation& there, const HookEvent& event);

} // namespace jumpring
