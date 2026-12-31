#include "cli/hook/translator.hpp"

#include "../core/fixture.hpp"
#include "core/error.hpp"
#include "core/json.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"
#include "test_cli.hpp"

#include <filesystem>
#include <string>
#include <vector>

using jumpring::ExitCode;
using jumpring::HookEvent;
using jumpring::Json;
using jumpring::json_string;
using jumpring::Output;

namespace {

Json parse(const std::string& text) {
  const auto parsed =
      jumpring::parse_json(text, {.max_size = 100'000, .max_depth = 20});
  REQUIRE_MESSAGE(parsed.value, parsed.error);
  return *parsed.value;
}

HookEvent decode_claude(const std::string& fixture) {
  return jumpring::claude_translator().decode(parse(read_fixture(fixture)));
}

Output hook(TestCli& cli, const std::string& harness,
            const std::string& input) {
  cli.invocation.read_stdin = [input] { return input; };
  return cli.run({"hook", harness});
}

// The string at this path of keys in the JSON that jr printed.
std::string text_at(const Output& output,
                    const std::vector<std::string>& keys) {
  const Json json = parse(output.out);
  const Json* value = &json;
  for (const std::string& key : keys) {
    value = value->find(key);
    REQUIRE(value != nullptr);
  }
  return value->text;
}

// What the agent gets to read when a session starts in the current directory.
std::string session_start_text(TestCli& cli) {
  const Output output =
      hook(cli, "jr",
           R"({"event":"session_start","session":"s","cwd":)" +
               json_string(cli.invocation.cwd.string()) + "}");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  return text_at(output, {"text"});
}

} // namespace

TEST_CASE("the claude translator reads a real session start") {
  const HookEvent event = decode_claude("claude_session_start.json");
  CHECK(event.kind == HookEvent::Kind::session_start);
  CHECK(event.session == "c99d2c47-0ec0-448c-941a-a67b19c3daa0");
  CHECK(event.cwd == "C:\\Users\\alex\\webapp");
  CHECK_FALSE(event.after_compaction);
}

TEST_CASE("the claude translator sees that a session was compacted") {
  const HookEvent event = decode_claude("claude_session_start_compact.json");
  CHECK(event.kind == HookEvent::Kind::session_start);
  CHECK(event.after_compaction);
}

TEST_CASE("the claude translator reads a real subagent start") {
  const HookEvent event = decode_claude("claude_subagent_start.json");
  CHECK(event.kind == HookEvent::Kind::subagent_start);
  CHECK(event.session == "c99d2c47-0ec0-448c-941a-a67b19c3daa0");
  CHECK(event.cwd == "C:\\Users\\alex\\webapp");
  CHECK_FALSE(event.after_compaction);
}

TEST_CASE("the claude translator passes over events that jr doesn't use") {
  CHECK(decode_claude("claude_post_tool_use_read.json").kind ==
        HookEvent::Kind::other);
}

TEST_CASE("jr hook claude answers a session start with the help and overview") {
  TestCli cli;
  put(cli, "A1000000", "TODO Say \"hi\"");
  const std::string expected = cli.run({"help"}).out + "\n" + cli.run({}).out;
  const Output output =
      hook(cli, "claude",
           R"({"hook_event_name":"SessionStart","source":"startup",)"
           R"("session_id":"s","cwd":)" +
               json_string(cli.invocation.cwd.string()) + "}");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(text_at(output, {"hookSpecificOutput", "hookEventName"}) ==
        "SessionStart");
  CHECK(text_at(output, {"hookSpecificOutput", "additionalContext"}) ==
        expected);
}

// It starts with an empty context, so it needs all that a session gets.
TEST_CASE("jr hook claude answers a subagent start like a session start") {
  TestCli cli;
  put(cli, "A1000000", "TODO One", ":NEEDS:    Z9Z00000\n");
  const std::string expected = session_start_text(cli);
  const Output output =
      hook(cli, "claude",
           R"({"hook_event_name":"SubagentStart","session_id":"s",)"
           R"("agent_id":"a","agent_type":"Explore","cwd":)" +
               json_string(cli.invocation.cwd.string()) + "}");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(text_at(output, {"hookSpecificOutput", "hookEventName"}) ==
        "SubagentStart");
  CHECK(text_at(output, {"hookSpecificOutput", "additionalContext"}) ==
        expected);
}

TEST_CASE("jr hook claude prints nothing for an event it doesn't use") {
  TestCli cli;
  const Output output =
      hook(cli, "claude", read_fixture("claude_post_tool_use_read.json"));
  CHECK(output.out.empty());
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("jr hook jr reads and writes jr's own format") {
  TestCli cli;
  const std::string expected = cli.run({"help"}).out + "\n" + cli.run({}).out;
  const Output output = hook(
      cli, "jr",
      R"({"event":"session_start","session":"s","after_compaction":true,"cwd":)" +
          json_string(cli.invocation.cwd.string()) + "}");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(text_at(output, {"answer"}) == "add_context");
  CHECK(text_at(output, {"text"}) == expected);
}

TEST_CASE("the jr translator reads every field") {
  const HookEvent event = jumpring::jr_translator().decode(
      parse(R"({"event":"session_start","session":"s","cwd":"/webapp",)"
            R"("after_compaction":true})"));
  CHECK(event.kind == HookEvent::Kind::session_start);
  CHECK(event.session == "s");
  CHECK(event.cwd == "/webapp");
  CHECK(event.after_compaction);
}

TEST_CASE("jr hook jr answers a subagent start like a session start") {
  TestCli cli;
  const std::string expected = session_start_text(cli);
  const Output output =
      hook(cli, "jr",
           R"({"event":"subagent_start","session":"s","cwd":)" +
               json_string(cli.invocation.cwd.string()) + "}");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(text_at(output, {"answer"}) == "add_context");
  CHECK(text_at(output, {"text"}) == expected);
}

TEST_CASE("the jr translator can answer nothing") {
  CHECK(jumpring::jr_translator().encode({}, {}) ==
        "{\"answer\":\"nothing\"}\n");
}

TEST_CASE("a hook looks for the project where the session is") {
  TestCli cli;
  const std::filesystem::path repo = cli.invocation.cwd / "webapp";
  std::filesystem::create_directories(repo / ".git");
  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector<std::string>{std::string(40, 'a')};
  };
  const Output output =
      hook(cli, "jr",
           R"({"event":"session_start","session":"s","cwd":)" +
               json_string(repo.string()) + "}");
  // What goes to stderr elsewhere is part of the context here: the agent never
  // sees a hook's stderr.
  CHECK(output.err.empty());
  CAPTURE(output.out);
  CHECK(text_at(output, {"text"})
            .ends_with("this repo has no project yet; jr add registers it\n"));
}

TEST_CASE("a session start says first if jr check finds problems") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One", ":NEEDS:    Z9Z00000\n");
  CHECK(session_start_text(cli).starts_with(
      "jr check finds 1 problem; run it to see the fix\n\njumpring (jr) "));
  put(cli, "B7Q00000", "TODO Two", ":NEEDS:    Z9Z00000\n");
  CHECK(session_start_text(cli).starts_with(
      "jr check finds 2 problems; run it to see the fixes\n\njumpring (jr) "));
}

TEST_CASE("a session start says nothing about cosmetic notes") {
  TestCli cli;
  std::filesystem::create_directories(cli.store());
  // A project without items.
  jumpring::write_file(jumpring::StoreLayout(cli.store()).projects,
                       "- webapp :: " + std::string(40, 'a') + "\n");
  REQUIRE(cli.run({"check"}).out.starts_with("cosmetic note"));
  CHECK(session_start_text(cli).starts_with("jumpring (jr) "));
}

// It's slow, and jr check still does it.
TEST_CASE("a session start doesn't run git in a repo that jr knows") {
  TestCli cli;
  const std::filesystem::path repo = cli.invocation.cwd / "webapp";
  std::filesystem::create_directories(repo / ".git");
  const jumpring::StoreLayout store(cli.store());
  std::filesystem::create_directories(store.paths.parent_path());
  jumpring::remember_repo(store,
                          {.path = repo, .roots = {std::string(40, 'a')}});
  cli.invocation.cwd = repo;
  int calls = 0;
  cli.invocation.root_commits = [&calls](const std::filesystem::path&) {
    ++calls;
    return std::vector<std::string>{std::string(40, 'a')};
  };
  session_start_text(cli);
  CHECK(calls == 0);
  cli.run({"check"});
  CHECK(calls > 0);
}

// Above 10,000 characters, Claude Code only shows the agent the start.
TEST_CASE("a session start's text stays short, whatever is in the items") {
  TestCli cli;
  const std::string long_text(5000, 'x');
  for (char c = 'A'; c <= 'H'; ++c) {
    for (const char* digits : {"1000000", "2000000"}) {
      put(cli, c + std::string(digits), "TODO " + long_text,
          ":SUMMARY:  " + long_text + "\n");
    }
  }
  CHECK(session_start_text(cli).size() < 8000);

  // In a repo without a project, jr also prints each line that it can't read.
  std::string projects;
  for (int i = 0; i < 60; ++i) {
    projects += "- " + std::string(300, 'y') + "\n";
  }
  jumpring::write_file(jumpring::StoreLayout(cli.store()).projects, projects);
  std::filesystem::create_directories(cli.invocation.cwd / ".git");
  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector<std::string>{std::string(40, 'a')};
  };
  REQUIRE(cli.run({}).err.size() > 10'000);
  const std::string text = session_start_text(cli);
  CHECK(text.size() < 10'000);
  CHECK(text.starts_with("jr check finds 60 problems"));
  CHECK(text.find("\n\nglobal: 16 ready") != std::string::npos);
  CHECK(text.find("  E1") != std::string::npos); // the ninth row of ten
  CHECK(text.ends_with("\xE2\x80\xA6\n"));
}

TEST_CASE("a hook that fails prints no answer and exits with 1") {
  TestCli cli;
  Output output;
  SUBCASE("not JSON") { output = hook(cli, "claude", "oops"); }
  SUBCASE("no event name") { output = hook(cli, "claude", "{}"); }
  SUBCASE("a field of the wrong type") {
    output = hook(cli, "claude",
                  R"({"hook_event_name":"SessionStart","session_id":1})");
  }
  SUBCASE("an event that jr's format doesn't have") {
    output = hook(cli, "jr", R"({"event":"sesion_start"})");
  }
  SUBCASE("an unknown harness") {
    output = hook(cli, "cluade", "{}");
    CHECK(output.err == "error: unknown harness cluade (known: claude, jr)\n");
  }
  SUBCASE("no harness") { output = cli.run({"hook"}); }
  SUBCASE("started by hand, without input") {
    cli.invocation.stdin_is_terminal = true;
    output = hook(cli, "claude", "{}");
  }
  CHECK(output.out.empty());
  CHECK(output.err.starts_with("error: "));
  CHECK(output.exit_code == ExitCode::invalid);
}

// Claude Code takes 2 as "block this", so jr's own codes must not get out.
TEST_CASE("a hook exits with 1 whatever went wrong") {
  TestCli cli;
  ExitCode code{};
  SUBCASE("ambiguous") { code = ExitCode::ambiguous_id; }
  SUBCASE("busy") { code = ExitCode::busy; }
  SUBCASE("failed") { code = ExitCode::failed; }
  cli.invocation.read_stdin = [code]() -> std::string {
    throw jumpring::JrError("made up", code);
  };
  const Output output = cli.run({"hook", "claude"});
  CHECK(output.out.empty());
  CHECK(output.err == "error: made up\n");
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("jr help doesn't list hook, but explains it if asked") {
  TestCli cli;
  CHECK(cli.run({"help"}).out.find("hook") == std::string::npos);
  CHECK(cli.run({"nope"}).err.find("hook") == std::string::npos);
  CHECK(cli.run({"hook", "--help"}).out.starts_with("jumpring hook HARNESS\n"));
}
