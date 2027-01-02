#include "cli/session.hpp"

#include "store/seen.hpp"

#include <string_view>

namespace jumpring {

namespace {

// An environment variable, or nothing if it's empty or not set.
std::optional<std::string> variable(const Invocation& invocation,
                                    std::string_view name) {
  const auto found = invocation.env.find(name);
  return found == invocation.env.end() || found->second.empty()
             ? std::nullopt
             : std::optional(found->second);
}

} // namespace

std::optional<std::string> session_key(const Invocation& invocation) {
  if (std::optional<std::string> key = variable(invocation, "JR_SESSION")) {
    return key;
  }
  // Every program that an agent starts gets its variables, such as a terminal
  // that the user then works in. Agents themselves don't run jr at a terminal.
  if (invocation.stdin_is_terminal || invocation.stdout_is_terminal) {
    return std::nullopt;
  }
  // In the shells of Claude Code.
  return variable(invocation, "CLAUDE_CODE_SESSION_ID");
}

std::string session_key(const Invocation& invocation,
                        const std::string& harness_id) {
  return variable(invocation, "JR_SESSION").value_or(harness_id);
}

void note_seen(const Invocation& invocation, const StoreLayout& store,
               const Id& id, std::uint64_t hash) {
  if (const std::optional<std::string> key = session_key(invocation)) {
    add_seen(store, *key, {{id, hash}}, invocation.now);
  }
}

void note_change(const Invocation& invocation, const StoreLayout& store,
                 const Id& id, const SavedItem& saved) {
  const std::optional<std::string> key = session_key(invocation);
  if (!key || saved.hash == saved.old_hash) {
    return;
  }
  const SeenItems seen = load_seen(store, *key);
  const auto found = seen.find(id);
  if (found != seen.end() && found->second == saved.old_hash) {
    add_seen(store, *key, {{id, saved.hash}}, invocation.now);
  }
}

} // namespace jumpring
