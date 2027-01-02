#pragma once

#include "cli/hook/translator.hpp"
#include "cli/run.hpp"

namespace jumpring {

// Names the items that the event's session has seen, and that changed since.
// Once the answer was printed, those it names count as seen again. What the
// session changed itself is left out: see note_change(). `there` is the
// invocation with the agent's directory.
HookAnswer tell_changes(const Invocation& there, const HookEvent& event);

} // namespace jumpring
