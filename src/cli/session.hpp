#pragma once

#include "cli/run.hpp"
#include "core/id.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"

#include <cstdint>
#include <optional>
#include <string>

// What the session that runs jr has seen. Outside of a session, which is how
// people mostly use jr, none of these do anything.
namespace jumpring {

// The key of the session, as for jr about --once: JR_SESSION, or else the ID
// that an agent's harness gives its shells. Nothing outside of a session.
std::optional<std::string> session_key(const Invocation& invocation);

// The same for a hook, which knows the harness's ID for the session from its
// input: JR_SESSION, or else `harness_id`.
std::string session_key(const Invocation& invocation,
                        const std::string& harness_id);

// Notes that the session has seen the item when its file had this hash.
void note_seen(const Invocation& invocation, const StoreLayout& store,
               const Id& id, std::uint64_t hash);

// Notes that the session itself changed the item, so that it isn't shown its
// own change. Only if it had seen the item as it was before: if not, there's
// something in it that the session doesn't know yet.
void note_change(const Invocation& invocation, const StoreLayout& store,
                 const Id& id, const SavedItem& saved);

} // namespace jumpring
