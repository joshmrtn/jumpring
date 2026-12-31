#include "cli/hook/translator.hpp"
#include "core/error.hpp"
#include "core/json.hpp"

#include <string>

namespace jumpring {

namespace {

HookEvent::Kind decode_kind(const std::string& event) {
  if (event == "session_start") {
    return HookEvent::Kind::session_start;
  }
  if (event == "subagent_start") {
    return HookEvent::Kind::subagent_start;
  }
  // Unlike a harness, whoever writes this format sends only events that are
  // meant for jr, so another name is a mistake.
  throw JrError("unknown event " + event +
                    " (known: session_start, subagent_start)",
                ExitCode::invalid);
}

HookEvent decode(const Json& input) {
  const HookEvent::Kind kind = decode_kind(string_field(input, "event"));
  const Json* compacted = input.find("after_compaction");
  if (compacted != nullptr && compacted->kind != Json::Kind::boolean) {
    throw JrError("after_compaction in the hook's input isn't true or false",
                  ExitCode::invalid);
  }
  return {.kind = kind,
          .session = string_field(input, "session"),
          .cwd = string_field(input, "cwd"),
          .after_compaction = compacted != nullptr && compacted->boolean};
}

std::string encode(const HookEvent& /*event*/, const HookAnswer& answer) {
  switch (answer.kind) {
  case HookAnswer::Kind::add_context:
    return R"({"answer":"add_context","text":)" + json_string(answer.text) +
           "}\n";
  case HookAnswer::Kind::nothing:
    break;
  }
  return "{\"answer\":\"nothing\"}\n";
}

} // namespace

Translator jr_translator() {
  return {.harness = "jr", .decode = decode, .encode = encode};
}

} // namespace jumpring
