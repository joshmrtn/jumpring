#pragma once

#include "core/json.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

// Between a harness, such as Claude Code, and jr's hooks. Only a translator
// knows what its harness's JSON looks like.
namespace jumpring {

// Something that happened in the harness, in jr's own terms.
struct HookEvent {
  enum class Kind {
    other, // nothing that jr has an answer to; the other fields aren't set
    session_start,
    subagent_start, // an agent that the session's own agent started
    user_message,   // the user sent the agent a message
    before_write,   // the agent is about to change a file
    before_command, // the agent is about to run a shell command
  };

  Kind kind = Kind::other;
  std::string session = {}; // the harness's ID for it
  std::string cwd = {};     // where the agent works, in UTF-8
  // Whether the session goes on after its context was summarized, so that the
  // agent may have lost what jr showed it before.
  bool after_compaction = false;

  // For before_write:
  std::string path = {}; // in UTF-8, without "..", absolute or from `cwd`
  std::string text = {}; // what will be written: all of the file, or a part
  // What `text` replaces, wherever it is in the file. If the harness doesn't
  // say, it's the whole file as it is now.
  std::optional<std::string> old_text = {};

  std::string command = {}; // for before_command: all of it, for any shell
};

// What jr wants the harness to do.
struct HookAnswer {
  enum class Kind {
    nothing,
    add_context, // show `text` to the agent
    deny,        // don't do it, and tell the agent why: `text`
  };

  Kind kind = Kind::nothing;
  std::string text = {};
  std::function<void()> after_print = {}; // as in Output
};

struct Translator {
  std::string_view harness; // as in jumpring hook HARNESS
  // Throws JrError if a field that jr needs is missing or has another type.
  HookEvent (*decode)(const Json& input);
  // What to print: the answer to this event.
  std::string (*encode)(const HookEvent& event, const HookAnswer& answer);
};

Translator claude_translator();

// jr's own format, for harnesses without a translator: HookEvent and HookAnswer
// as JSON, field for field.
Translator jr_translator();

// The string under this key. Throws JrError if there's none.
const std::string& string_field(const Json& input, std::string_view key);

// A path from JSON, which is in UTF-8.
std::filesystem::path utf8_path(const std::string& text);

} // namespace jumpring
