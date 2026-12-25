#pragma once

#include "cli/run.hpp"
#include "store/layout.hpp"

namespace jumpring {

// The user's store, created if it doesn't exist yet: JR_DIR if that's set, else
// .jr in the home directory. Commands that use the store call this themselves,
// so the others don't create one. Throws JrError if there is neither.
StoreLayout open_store(const Invocation& invocation);

} // namespace jumpring
