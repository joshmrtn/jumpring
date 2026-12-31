#pragma once

#include "core/json.hpp"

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
  };

  Kind kind = Kind::other;
  std::string session = {}; // the harness's ID for it
  std::string cwd = {};     // where the agent works, in UTF-8
  // Whether the session goes on after its context was summarized, so that the
  // agent may have lost what jr showed it before.
  bool after_compaction = false;
};

// What jr wants the harness to do.
struct HookAnswer {
  enum class Kind {
    nothing,
    add_context, // show `text` to the agent
  };

  Kind kind = Kind::nothing;
  std::string text = {};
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

} // namespace jumpring
