#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/hook/changes.hpp"
#include "cli/hook/leaks.hpp"
#include "cli/hook/translator.hpp"
#include "cli/open_store.hpp"
#include "cli/run.hpp"
#include "cli/session.hpp"
#include "core/error.hpp"
#include "core/json.hpp"
#include "core/utf8.hpp"
#include "store/seen.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

namespace jumpring {

const std::string& string_field(const Json& input, std::string_view key) {
  const Json* value = input.find(key);
  if (value == nullptr || value->kind != Json::Kind::string) {
    throw JrError("the hook's input has no text in " + std::string(key),
                  ExitCode::invalid);
  }
  return value->text;
}

std::filesystem::path utf8_path(const std::string& text) {
  // As char8_t, because Windows takes plain char for its old encoding.
  return {std::u8string(text.begin(), text.end())};
}

namespace {

Translator find_translator(const Args& args) {
  const std::array translators = {claude_translator(), jr_translator()};
  std::string known = " (known: ";
  for (const Translator& translator : translators) {
    known += translator.harness;
    known += &translator == &translators.back() ? ")" : ", ";
  }
  if (args.positionals.size() != 1) {
    throw JrError("hook takes the name of one harness" + known,
                  ExitCode::invalid);
  }
  const std::string& name = args.positionals.front();
  const auto* const found =
      std::ranges::find(translators, name, &Translator::harness);
  if (found == translators.end()) {
    throw JrError("unknown harness " + name + known, ExitCode::invalid);
  }
  return *found;
}

Json read_input(const Invocation& invocation) {
  // Room for a whole file, which is what an agent's write to one sends.
  constexpr std::size_t max_size = std::size_t{64} * 1024 * 1024;
  constexpr std::size_t max_depth = 100;
  if (invocation.stdin_is_terminal) {
    throw JrError("hook is for a harness to call, with an event on stdin",
                  ExitCode::invalid);
  }
  ParsedJson input = parse_json(invocation.read_stdin(),
                                {.max_size = max_size, .max_depth = max_depth});
  if (!input.value) {
    throw JrError("can't read the hook's input: " + input.error,
                  ExitCode::invalid);
  }
  return *input.value;
}

// "jr check finds 2 problems; run it to see the fixes", or empty if it finds
// none.
std::string problems_line(const Invocation& invocation) {
  const std::size_t count = count_problems(invocation);
  if (count == 0) {
    return "";
  }
  return "jr check finds " + std::to_string(count) +
         (count == 1 ? " problem; run it to see the fix\n"
                     : " problems; run it to see the fixes\n");
}

// What an agent needs to start with: how to use jr, and what's there to do.
HookAnswer introduce(Context& context) {
  std::string text = problems_line(context.invocation);
  if (!text.empty()) {
    text += '\n';
  }
  const Output output = overview(context);
  text += help_text(context.commands);
  text += '\n';
  // With what jr says on stderr: there, the agent wouldn't see it. Last, since
  // only that can be long: it names every damaged file.
  text += output.out + output.err;
  return {.kind = HookAnswer::Kind::add_context, .text = std::move(text)};
}

HookAnswer answer(const Context& caller, const HookEvent& event) {
  // Where the agent works, which needn't be where the harness runs its hooks.
  Invocation there = caller.invocation;
  there.cwd /= utf8_path(event.cwd);
  Context context{.invocation = there, .commands = caller.commands};
  switch (event.kind) {
  case HookEvent::Kind::session_start:
    if (event.after_compaction) {
      forget_context(open_store(there), session_key(there, event.session),
                     there.now);
    }
    return introduce(context);
  case HookEvent::Kind::subagent_start:
    return introduce(context);
  case HookEvent::Kind::user_message:
    return tell_changes(there, event);
  case HookEvent::Kind::before_write:
    return check_write(there, event);
  case HookEvent::Kind::before_command:
    return check_command(there, event);
  case HookEvent::Kind::other:
    break;
  }
  return {};
}

// The answer with its text cut off if it's long. Of a text above 10,000
// characters, Claude Code only shows the agent the first 2,000: at a session's
// start, that would be just the help.
HookAnswer shortened(HookAnswer answer) {
  constexpr std::size_t max_text = 9'500;
  if (std::string shorter = shorten_utf8(answer.text, max_text);
      shorter != answer.text) {
    answer.text = std::move(shorter) + '\n';
  }
  return answer;
}

// Whatever goes wrong, the exit code is 1. Claude Code then shows the message
// and goes on, but 2, which is one of jr's own codes, would block the agent.
Output hook(Context& context, const Args& args) {
  try {
    const Translator translator = find_translator(args);
    const HookEvent event = translator.decode(read_input(context.invocation));
    const HookAnswer reply = shortened(answer(context, event));
    return {.out = translator.encode(event, reply),
            .after_print = reply.after_print};
  } catch (const std::exception& error) {
    return {.err = std::string("error: ") + error.what() + "\n",
            .exit_code = ExitCode::invalid};
  }
}

constexpr std::string_view hook_usage =
    R"(jumpring hook HARNESS
    Answer an event of an AI agent's harness, for the harness's hooks to call.
)";

constexpr std::string_view hook_details =
    R"(HARNESS is claude, for Claude Code, or jr, for jr's own format. The event is
JSON on stdin, and so is the answer on stdout.

If anything goes wrong, it prints no answer and exits with 1, so that the agent
can go on.
)";

} // namespace

Command hook_command() {
  return {.name = "hook",
          .flags = {},
          .handler = hook,
          .usage = hook_usage,
          .details = hook_details,
          .listed = false};
}

} // namespace jumpring
