#include "cli/hook/translator.hpp"
#include "core/error.hpp"
#include "core/json.hpp"

#include <string>
#include <string_view>

// Claude Code's hooks: https://code.claude.com/docs/en/hooks
namespace jumpring {

namespace {

// The write or command that a tool call will do. Kind::other if it's another
// tool.
HookEvent decode_tool_call(const Json& input) {
  const std::string& tool = string_field(input, "tool_name");
  const bool is_shell = tool == "Bash" || tool == "PowerShell";
  const bool is_notebook = tool == "NotebookEdit";
  if (!is_shell && tool != "Edit" && tool != "Write" && !is_notebook) {
    return {};
  }
  const Json* found = input.find("tool_input");
  if (found == nullptr) {
    throw JrError("the hook's input has no tool_input", ExitCode::invalid);
  }
  const Json& call = *found;
  HookEvent event = {.kind = HookEvent::Kind::before_write,
                     .session = string_field(input, "session_id"),
                     .cwd = string_field(input, "cwd")};
  if (is_shell) {
    event.kind = HookEvent::Kind::before_command;
    event.command = string_field(call, "command");
    return event;
  }
  event.path = string_field(call, is_notebook ? "notebook_path" : "file_path");
  if (tool == "Edit") {
    event.text = string_field(call, "new_string");
    event.old_text = string_field(call, "old_string");
  } else {
    event.text = string_field(call, is_notebook ? "new_source" : "content");
  }
  return event;
}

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
  if (name == "UserPromptSubmit") {
    return {.kind = HookEvent::Kind::user_message,
            .session = string_field(input, "session_id"),
            .cwd = string_field(input, "cwd")};
  }
  if (name == "PreToolUse") {
    return decode_tool_call(input);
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
  case HookEvent::Kind::user_message:
    return "UserPromptSubmit";
  case HookEvent::Kind::before_write:
  case HookEvent::Kind::before_command:
    return "PreToolUse";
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
  case HookAnswer::Kind::deny:
    return R"({"hookSpecificOutput":{"hookEventName":)" +
           json_string(event_name(event.kind)) +
           R"(,"permissionDecision":"deny","permissionDecisionReason":)" +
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
