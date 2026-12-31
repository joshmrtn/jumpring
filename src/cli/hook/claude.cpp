#include "cli/hook/translator.hpp"
#include "core/json.hpp"

#include <string>
#include <string_view>

// Claude Code's hooks: https://code.claude.com/docs/en/hooks
namespace jumpring {

namespace {

HookEvent decode(const Json& input) {
  const std::string& name = string_field(input, "hook_event_name");
  if (name == "SessionStart") {
    return {.kind = HookEvent::Kind::session_start,
            .session = string_field(input, "session_id"),
            .cwd = string_field(input, "cwd"),
            .after_compaction = string_field(input, "source") == "compact"};
  }
  if (name == "SubagentStart") {
    return {.kind = HookEvent::Kind::subagent_start,
            .session = string_field(input, "session_id"),
            .cwd = string_field(input, "cwd")};
  }
  return {};
}

// The answer has to repeat the event's name.
std::string_view event_name(HookEvent::Kind kind) {
  switch (kind) {
  case HookEvent::Kind::session_start:
    return "SessionStart";
  case HookEvent::Kind::subagent_start:
    return "SubagentStart";
  case HookEvent::Kind::other:
    break;
  }
  return "";
}

std::string encode(const HookEvent& event, const HookAnswer& answer) {
  switch (answer.kind) {
  case HookAnswer::Kind::add_context:
    return R"({"hookSpecificOutput":{"hookEventName":)" +
           json_string(event_name(event.kind)) + R"(,"additionalContext":)" +
           json_string(answer.text) + "}}\n";
  case HookAnswer::Kind::nothing:
    break;
  }
  return "";
}

} // namespace

Translator claude_translator() {
  return {.harness = "claude", .decode = decode, .encode = encode};
}

} // namespace jumpring
