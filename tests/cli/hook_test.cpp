#include "cli/hook/translator.hpp"

#include "../core/fixture.hpp"
#include "core/error.hpp"
#include "core/json.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"
#include "test_cli.hpp"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using jumpring::ExitCode;
using jumpring::HookEvent;
using jumpring::Json;
using jumpring::json_string;
using jumpring::Output;
using jumpring::StoreLayout;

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

// A git repo called webapp, as far as jr can tell.
std::filesystem::path make_repo(const TestCli& cli) {
  std::filesystem::path repo = cli.invocation.cwd / "webapp";
  std::filesystem::create_directories(repo / ".git");
  return repo;
}

// What jr says to an agent that is about to write `text` to `path`. `more` is
// other fields of the event.
Output before_write(TestCli& cli, const std::filesystem::path& path,
                    const std::string& text, const std::string& more = "") {
  return hook(cli, "jr",
              R"({"event":"before_write","session":"s","cwd":)" +
                  json_string(cli.invocation.cwd.string()) + R"(,"path":)" +
                  json_string(path.string()) + R"(,"text":)" +
                  json_string(text) + more + "}");
}

// What jr says to an agent that is about to run `command` in `cwd`.
Output before_command(TestCli& cli, const std::filesystem::path& cwd,
                      const std::string& command) {
  return hook(cli, "jr",
              R"({"event":"before_command","session":"s","cwd":)" +
                  json_string(cwd.string()) + R"(,"command":)" +
                  json_string(command) + "}");
}

constexpr std::string_view nothing = "{\"answer\":\"nothing\"}\n";

// The event of a message that the user sends to session "s".
std::string user_message(const TestCli& cli) {
  return R"({"event":"user_message","session":"s","cwd":)" +
         json_string(cli.invocation.cwd.string()) + "}";
}

// What jr tells the agent then. Empty if that's nothing.
std::string changes_text(TestCli& cli) {
  const Output output = hook(cli, "jr", user_message(cli));
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  return output.out == nothing ? "" : text_at(output, {"text"});
}

// Runs jr in session "s", or outside of any.
void run_in_session(TestCli& cli, const std::vector<std::string>& args) {
  cli.invocation.env["JR_SESSION"] = "s";
  CHECK(cli.run(args).exit_code == ExitCode::success);
  cli.invocation.env.erase("JR_SESSION");
}

void run_as_user(TestCli& cli, const std::vector<std::string>& args) {
  CHECK(cli.run(args).exit_code == ExitCode::success);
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

TEST_CASE("the claude translator reads a real message from the user") {
  const HookEvent event = decode_claude("claude_user_prompt_submit.json");
  CHECK(event.kind == HookEvent::Kind::user_message);
  CHECK(event.session == "c99d2c47-0ec0-448c-941a-a67b19c3daa0");
  CHECK(event.cwd == "C:\\Users\\alex\\webapp");
}

TEST_CASE("the claude translator reads real calls of the tools that write") {
  HookEvent event = decode_claude("claude_pre_tool_use_edit.json");
  CHECK(event.kind == HookEvent::Kind::before_write);
  CHECK(event.session == "c99d2c47-0ec0-448c-941a-a67b19c3daa0");
  CHECK(event.cwd == "C:\\Users\\alex\\webapp");
  CHECK(event.path == "C:\\Users\\alex\\webapp\\config.txt");
  CHECK(event.text == "port = 8080");
  CHECK(event.old_text == "port = 80");

  event = decode_claude("claude_pre_tool_use_write.json");
  CHECK(event.kind == HookEvent::Kind::before_write);
  CHECK(event.path == "C:\\Users\\alex\\webapp\\notes.txt");
  CHECK(event.text == "hello");
  CHECK_FALSE(event.old_text);

  event = decode_claude("claude_pre_tool_use_notebook_edit.json");
  CHECK(event.kind == HookEvent::Kind::before_write);
  CHECK(event.path == "C:\\Users\\alex\\webapp\\plot.ipynb");
  CHECK(event.text == "x = 2");
  CHECK_FALSE(event.old_text);
}

TEST_CASE("the claude translator reads real calls of both shells") {
  for (const char* fixture : {"claude_pre_tool_use_bash.json",
                              "claude_pre_tool_use_powershell.json"}) {
    CAPTURE(fixture);
    const HookEvent event = decode_claude(fixture);
    CHECK(event.kind == HookEvent::Kind::before_command);
    CHECK(event.session == "c99d2c47-0ec0-448c-941a-a67b19c3daa0");
    CHECK(event.cwd == "C:\\Users\\alex\\webapp");
    CHECK(event.command == "git status --short");
  }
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

TEST_CASE("a write that gives away an item is denied, with the reason") {
  TestCli cli;
  put(cli, "A4K00000", "TODO Fix the login page");
  const Output output =
      before_write(cli, make_repo(cli) / "a.cpp", "int a;\n// see #A4K\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(text_at(output, {"answer"}) == "deny");
  CHECK(text_at(output, {"text"}) ==
        "jr stopped this write: others can read what's in a repo, and the new "
        "text names private items\n"
        "line 2: #A4K -> A4K TODO Fix the login page\n"
        "1 leak: only you can look up these items, so write what they say "
        "instead\n");
}

TEST_CASE("a write without leaks goes on") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  CHECK(before_write(cli, make_repo(cli) / "a.cpp", "#include #B7Q\n").out ==
        nothing);
}

TEST_CASE("only writes to a repo are checked, and none to the store") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  CHECK(before_write(cli, cli.invocation.cwd / "a.txt", "#A4K").out == nothing);
  // The store can be a repo itself, or be inside one.
  std::filesystem::create_directories(cli.invocation.cwd / ".git");
  CHECK(text_at(before_write(cli, cli.invocation.cwd / "a.txt", "#A4K"),
                {"answer"}) == "deny");
  CHECK(before_write(cli, cli.store() / "items" / "new.org", "#A4K").out ==
        nothing);
}

TEST_CASE("a relative path starts where the agent works") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  make_repo(cli);
  CHECK(text_at(before_write(cli, "webapp/new/a.txt", "#A4K"), {"answer"}) ==
        "deny");
}

TEST_CASE("the repo of a private project may name items") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::filesystem::path file = make_repo(cli) / "a.txt";
  const std::string root(40, 'a');
  cli.invocation.root_commits = [&root](const std::filesystem::path&) {
    return std::vector<std::string>{root};
  };
  const std::filesystem::path projects =
      jumpring::StoreLayout(cli.store()).projects;
  jumpring::write_file(projects, "- webapp :: :PRIVATE: " + root + "\n");
  CHECK(before_write(cli, file, "#A4K").out == nothing);

  jumpring::write_file(
      projects, "- webapp :: " + root +
                    "\n- notes :: :PRIVATE: " + std::string(40, 'b') + "\n");
  CHECK(text_at(before_write(cli, file, "#A4K"), {"answer"}) == "deny");
  // Forks share a root commit, and this can be the public one.
  jumpring::write_file(projects, "- webapp :: " + root +
                                     "\n- notes :: :PRIVATE: " + root + "\n");
  CHECK(text_at(before_write(cli, file, "#A4K"), {"answer"}) == "deny");
}

// Else the agent couldn't improve a text that has a leak already.
TEST_CASE("a write is only denied for leaks that it adds") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  put(cli, "B7Q00000", "TODO Two");
  const std::filesystem::path file = make_repo(cli) / "a.txt";
  std::string old_text = "tpyo #A4K #A4K";
  std::string more;
  SUBCASE("the harness says what the old text is") {
    more = R"(,"old_text":)" + json_string(old_text);
  }
  SUBCASE("it doesn't: then it's what is in the file") {
    jumpring::write_file(file, old_text);
  }
  CHECK(before_write(cli, file, "typo #A4K #A4K", more).out == nothing);
  CHECK(before_write(cli, file, "typo #A4K", more).out == nothing);
  // The same item, written in another way.
  CHECK(before_write(cli, file, "typo a4k00000", more).out == nothing);

  // Which one is new can't be told, so all of that item's are listed.
  const std::string third =
      text_at(before_write(cli, file, "#A4K #A4K #A4K", more), {"text"});
  CHECK(third.find("\n3 leaks: ") != std::string::npos);
  const std::string other =
      text_at(before_write(cli, file, "#A4K #B7Q", more), {"text"});
  CHECK(other.find("#A4K") == std::string::npos);
  CHECK(other.find("line 1: #B7Q -> B7Q TODO Two\n1 leak: ") !=
        std::string::npos);
}

// The # and the rest of the ID can be on either side of what's replaced.
TEST_CASE("a leak that an edit completes is found, with its line in the file") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::filesystem::path file = make_repo(cli) / "a.txt";
  jumpring::write_file(file, "one\nsee #TODO_ID\nand #TODO_ID\n");
  const std::string reason = text_at(
      before_write(cli, file, "A4K", R"(,"old_text":"TODO_ID")"), {"text"});
  CHECK(reason.find("\nline 2: #A4K -> A4K TODO One\n"
                    "line 3: #A4K -> A4K TODO One\n2 leaks: ") !=
        std::string::npos);
  CHECK(before_write(cli, file, "B7Q", R"(,"old_text":"TODO_ID")").out ==
        nothing);
}

TEST_CASE("a repo is only private if git says so now") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::filesystem::path repo = make_repo(cli);
  const std::string root(40, 'a');
  const jumpring::StoreLayout store(cli.store());
  std::filesystem::create_directories(store.paths.parent_path());
  jumpring::remember_repo(store, {.path = repo, .roots = {root}});
  jumpring::write_file(store.projects, "- notes :: :PRIVATE: " + root + "\n");
  SUBCASE("another repo is at the path of a private one") {
    cli.invocation.root_commits = [](const std::filesystem::path&) {
      return std::vector<std::string>{std::string(40, 'b')};
    };
  }
  SUBCASE("git fails") {
    cli.invocation.root_commits = [](const std::filesystem::path&)
        -> std::optional<std::vector<std::string>> {
      throw jumpring::JrError("made up", ExitCode::failed);
    };
  }
  CHECK(text_at(before_write(cli, repo / "a.txt", "#A4K"), {"answer"}) ==
        "deny");
}

TEST_CASE("the reason for a denied write stays short") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  std::string text;
  for (int i = 0; i < 1000; ++i) {
    text += "#A4K\n";
  }
  const std::string reason =
      text_at(before_write(cli, make_repo(cli) / "a.txt", text), {"text"});
  CHECK(reason.size() < 10'000);
  CHECK(reason.starts_with("jr stopped this write"));
}

TEST_CASE("jr hook claude denies each kind of edit that leaks") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::string file = json_string((make_repo(cli) / "a.ipynb").string());
  std::string tool;
  SUBCASE("Edit") {
    tool = R"("Edit","tool_input":{"old_string":"","new_string":"#A4K",)"
           R"("file_path":)";
  }
  SUBCASE("Write") {
    tool = R"("Write","tool_input":{"content":"#A4K","file_path":)";
  }
  SUBCASE("NotebookEdit") {
    tool = R"("NotebookEdit","tool_input":{"new_source":"#A4K",)"
           R"("notebook_path":)";
  }
  const Output output =
      hook(cli, "claude",
           R"({"hook_event_name":"PreToolUse","session_id":"s","cwd":)" +
               json_string(cli.invocation.cwd.string()) + R"(,"tool_name":)" +
               tool + file + "}}");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(text_at(output, {"hookSpecificOutput", "hookEventName"}) ==
        "PreToolUse");
  CHECK(text_at(output, {"hookSpecificOutput", "permissionDecision"}) ==
        "deny");
  CHECK(text_at(output, {"hookSpecificOutput", "permissionDecisionReason"})
            .find("#A4K -> A4K TODO One") != std::string::npos);
}

TEST_CASE("a commit that names an item is denied, with the reason") {
  TestCli cli;
  put(cli, "A4K00000", "TODO Fix the login page");
  const Output output = before_command(
      cli, make_repo(cli), "git add a.cpp &&\n  git commit -m 'fix #A4K'");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(text_at(output, {"answer"}) == "deny");
  CHECK(text_at(output, {"text"}) ==
        "jr stopped this command: others can read what it commits or posts, "
        "and it names private items. If a name is only there for jr, run that "
        "part on its own\n"
        "line 2: #A4K -> A4K TODO Fix the login page\n"
        "1 leak: only you can look up these items, so write what they say "
        "instead\n");
}

TEST_CASE("only commands that commit or post are checked") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::filesystem::path repo = make_repo(cli);
  for (const char* command :
       {"git commit -m '#A4K'", "git -C ../api -c a.b=c commit -m '#A4K'",
        "git.exe commit -m '#A4K'", "/usr/bin/git commit -m '#A4K'",
        "$(git commit -m a4k00000)", "git tag -a v1 -m '#A4K'",
        "gh pr create --title '#A4K'", "cd x;gh issue comment 5 -b '#A4K'",
        "& 'C:\\bin\\gh.exe' api repos/a/b/issues -f body='#A4K'",
        "gh pr create --body-file - <<'EOF'\nsee #A4K\nEOF"}) {
    CAPTURE(command);
    CHECK(text_at(before_command(cli, repo, command), {"answer"}) == "deny");
  }
  for (const char* command :
       {"jr done '#A4K'", "jr show '#A4K'; git status", "git log --grep '#A4K'",
        "echo commit '#A4K'", "echo '#A4K' > high", "git commit -m '#B7Q'",
        "gh pr view", ""}) {
    CAPTURE(command);
    CHECK(before_command(cli, repo, command).out == nothing);
  }
}

TEST_CASE("a commit is checked like a write to the repo it's run in") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::string commit = "git commit -m '#A4K'";
  CHECK(before_command(cli, cli.invocation.cwd, commit).out == nothing);
  std::filesystem::create_directories(cli.store() / ".git");
  CHECK(before_command(cli, cli.store(), commit).out == nothing);

  const std::string root(40, 'a');
  cli.invocation.root_commits = [&root](const std::filesystem::path&) {
    return std::vector<std::string>{root};
  };
  jumpring::write_file(jumpring::StoreLayout(cli.store()).projects,
                       "- webapp :: :PRIVATE: " + root + "\n");
  CHECK(before_command(cli, make_repo(cli), commit).out == nothing);
}

// It can post anywhere, wherever it's run.
TEST_CASE("what gh posts is checked everywhere") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::string post = "gh issue create -R alex/webapp -t '#A4K'";
  CHECK(text_at(before_command(cli, cli.invocation.cwd, post), {"answer"}) ==
        "deny");
  CHECK(text_at(before_command(cli, cli.store(), post), {"answer"}) == "deny");
}

TEST_CASE("the files that a gh command names are checked") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::filesystem::path dir = cli.invocation.cwd / "my drafts";
  std::filesystem::create_directories(dir);
  jumpring::write_file(dir / "body.md", "Fixes the login.\nSee #A4K\n");
  jumpring::write_file(cli.invocation.cwd / "body.md", "See #A4K\n");
  cli.invocation.env.emplace("DRAFTS", dir.string());
  cli.invocation.env.emplace("HERE", cli.invocation.cwd.string());
  const std::string path = (dir / "body.md").string();
  for (const std::string& command : std::vector<std::string>{
           "gh pr create -t x --body-file body.md",
           "gh pr create --body-file=body.md",
           "gh pr edit 5 -F 'body.md'",
           "gh pr create --body \"$(cat \"body.md\")\"",
           "gh issue create --body-file - < body.md",
           "cat body.md | gh issue create --body-file -",
           "gh api repos/a/b/issues -F body=@body.md",
           "gh pr create --body (Get-Content -Raw body.md)",
           "gh pr create --body-file '" + path + "'",
           "gh pr create --body-file \"" + path + "\"",
           "gh pr create --body-file $HERE/body.md",
           "gh pr create --body-file \"$HERE\"/body.md",
           "gh pr create --body-file \"${DRAFTS}/body.md\"",
           R"(gh pr create --body-file "$env:DRAFTS\body.md")",
           "S=$HERE; gh pr create --body-file $S/body.md",
           "S=\"" + dir.string() + "\"\ngh pr edit 5 -F \"$S/body.md\"",
           "$S = '" + dir.string() + "'; gh pr edit 5 -F \"$S/body.md\"",
           R"(S="$HERE" && T="$S/my drafts" && gh pr edit -F "$T/body.md")",
       }) {
    CAPTURE(command);
#ifndef _WIN32
    if (command.find('\\') != std::string::npos) {
      continue; // it's PowerShell with a path of Windows
    }
#endif
    CHECK(text_at(before_command(cli, cli.invocation.cwd, command),
                  {"answer"}) == "deny");
  }
  const std::string reason =
      text_at(before_command(cli, cli.invocation.cwd,
                             "gh pr create --body-file 'my drafts/body.md'"),
              {"text"});
  CHECK(reason.find("my drafts/body.md:2: #A4K -> A4K TODO One\n") !=
        std::string::npos);
}

// Each of these hides the path in a way that a shell still understands.
TEST_CASE("the files of a gh command are found however their path is written") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::filesystem::path cwd = cli.invocation.cwd;
  cli.invocation.home = cwd / "home";
  cli.invocation.env.emplace("DRAFTS", (cwd / "my drafts").string());
  cli.invocation.env.emplace("HERE", cwd.string());
  for (const char* dir : {"my drafts", "home/drafts", "packages/@scope"}) {
    std::filesystem::create_directories(cwd / dir);
    jumpring::write_file(cwd / dir / "leak.md", "See #A4K\n");
  }
  jumpring::write_file(cwd / "bad.md", "See #A4K\n");
  jumpring::write_file(cwd / "ok.md", "Fixes the login.\n");
  for (const std::string& command : std::vector<std::string>{
           R"(gh api repos/a/b/issues -F "body=@my drafts/leak.md")",
           "gh pr create --body-file packages/@scope/leak.md",
           "gh pr create --body-file=packages/@scope/leak.md",
           R"(gh pr create -F my\ drafts/leak.md)",
           "gh pr create -F my` drafts/leak.md",
           "gh pr create --body (Get-Content -Raw bad.md,ok.md)",
           "if ($ok) {gh pr create --body-file bad.md}",
           "if ($ok) {gh pr create --body-file ${HERE}/bad.md}",
           "gh pr create --body-file \"$env:drafts/leak.md\"",
           "$Dir = 'my drafts'; gh pr create -F \"$dir/leak.md\"",
           "F=bad.md; gh pr edit 1 -F $F; F=ok.md; gh pr edit 2 -F $F",
           "F=bad.md; [ $F = x ] || gh pr edit 1 -F $F",
           R"(S="$HERE"/home; gh pr create -F "$S/drafts/leak.md")",
           R"(S=$HERE/"my drafts"; gh pr create -F "$S/leak.md")",
           R"(S=my\ drafts; gh pr create -F "$S/leak.md")",
           "gh pr create --body-file ~/drafts/leak.md",
           R"(gh pr create --body (Get-Content -Raw ~\drafts/leak.md))",
           "gh pr create --body-file $HOME/drafts/leak.md",
       }) {
    CAPTURE(command);
    CHECK(text_at(before_command(cli, cwd, command), {"answer"}) == "deny");
  }
}

TEST_CASE("a file that can't be read doesn't hide the other leaks") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::filesystem::path cwd = cli.invocation.cwd;
  jumpring::write_file(cwd / "locked.md", "text");
  // On Windows, nobody else can read it now. Elsewhere, this changes nothing.
  const auto lock = jumpring::try_lock_file(cwd / "locked.md");
  REQUIRE(lock);
  CHECK(text_at(
            before_command(cli, cwd, "gh pr create --body '#A4K' 2> locked.md"),
            {"answer"}) == "deny");
}

// Otherwise, an agent that repairs it and posts it in one command is stuck.
TEST_CASE("the denial says to repair a file in a command of its own") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::filesystem::path cwd = cli.invocation.cwd;
  jumpring::write_file(cwd / "body.md", "#A4K");
  const std::string advice = "change it in a command of its own";
  CHECK(text_at(before_command(cli, cwd, "gh pr create -F body.md"), {"text"})
            .find(advice) != std::string::npos);
  CHECK(text_at(before_command(cli, cwd, "gh pr create -b '#A4K'"), {"text"})
            .find(advice) == std::string::npos);
}

// It mounts the user's directory for temporary files there.
TEST_CASE("a file in Git Bash's /tmp is found on Windows") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  jumpring::write_file(cli.invocation.cwd / "jr-test-body.md", "#A4K");
  const std::string command = "gh pr create --body-file /tmp/jr-test-body.md";
  CHECK(before_command(cli, cli.invocation.cwd, command).out == nothing);
  cli.invocation.env.emplace("TEMP", cli.invocation.cwd.string());
  CHECK(text_at(before_command(cli, cli.invocation.cwd, command), {"answer"}) ==
        "deny");
}

TEST_CASE("files of a gh command that can't leak are passed over") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  const std::filesystem::path cwd = cli.invocation.cwd;
  std::filesystem::create_directories(cwd / "docs");
  jumpring::write_file(cwd / "ok.md", "Fixes the login.\n");
  jumpring::write_file(cwd / "jr.exe", std::string("\0 #A4K ", 7));
  jumpring::write_file(cwd / "body.md", "#A4K");
  for (const char* command :
       {"gh pr create --body-file ok.md", "gh pr create --body-file gone.md",
        "gh pr create --body-file $NOPE/body.md", "gh pr view docs",
        "gh release upload v1 jr.exe",
        // Git commits are for the git hook: it sees the message in any case.
        "git commit -F body.md"}) {
    CAPTURE(command);
    CHECK(before_command(cli, cwd, command).out == nothing);
  }
}

// They can't leak, so a session without a store doesn't get one for them.
TEST_CASE("other commands don't touch the store") {
  TestCli cli;
  CHECK(before_command(cli, make_repo(cli), "make test").out == nothing);
  CHECK_FALSE(std::filesystem::exists(cli.store()));
}

TEST_CASE("jr hook claude denies commands of both shells") {
  TestCli cli;
  put(cli, "A4K00000", "TODO One");
  std::string tool;
  SUBCASE("Bash") { tool = "Bash"; }
  SUBCASE("PowerShell") { tool = "PowerShell"; }
  const Output output =
      hook(cli, "claude",
           R"({"hook_event_name":"PreToolUse","session_id":"s","cwd":)" +
               json_string(cli.invocation.cwd.string()) + R"(,"tool_name":")" +
               tool + R"(","tool_input":{"command":"gh pr edit -b '#A4K'"}})");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(text_at(output, {"hookSpecificOutput", "hookEventName"}) ==
        "PreToolUse");
  CHECK(text_at(output, {"hookSpecificOutput", "permissionDecision"}) ==
        "deny");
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

TEST_CASE("a user's message tells the agent which seen items changed") {
  TestCli cli;
  put(cli, "A1000000", "TODO First");
  put(cli, "B1000000", "TODO Second");
  put(cli, "C1000000", "TODO Never seen");
  put(cli, "D1000000", "TODO Unchanged");
  for (const std::string id : {"A10", "B10", "D10"}) {
    run_in_session(cli, {"show", id});
  }
  CHECK(changes_text(cli).empty());

  run_as_user(cli, {"comment", "A10", "Have a look"});
  run_as_user(cli, {"done", "B10"});
  run_as_user(cli, {"edit", "C10", "-p", "1"});
  CHECK(changes_text(cli) ==
        "Changed since you last saw them; jr show has the details:\n"
        "  A10 TODO First\n"
        "  B10 DONE Second\n");
  CHECK(changes_text(cli).empty()); // only once

  run_as_user(cli, {"edit", "A10", "-p", "1"});
  CHECK(changes_text(cli) ==
        "Changed since you last saw it; jr show has the details:\n"
        "  A10 TODO First\n");
}

TEST_CASE("a user's message doesn't bring up the agent's own changes") {
  TestCli cli;
  put(cli, "A1000000", "TODO First");
  run_in_session(cli, {"show", "A10"});
  run_in_session(cli, {"comment", "A10", "Started"});
  run_in_session(cli, {"add", "New", "--global"});
  CHECK(changes_text(cli).empty());
}

TEST_CASE("changes come up again if jr couldn't print them") {
  TestCli cli;
  put(cli, "A1000000", "TODO First");
  run_in_session(cli, {"show", "A10"});
  run_as_user(cli, {"comment", "A10", "Hello"});
  cli.invocation.read_stdin = [&] { return user_message(cli); };
  CHECK(cli.run_unprinted({"hook", "jr"}).out != nothing);
  CHECK_FALSE(changes_text(cli).empty());
  CHECK(changes_text(cli).empty());
}

TEST_CASE("many changes at once are counted, not all listed") {
  TestCli cli;
  const std::string digits = "ABCDEFGHJKMN";
  for (const char digit : digits) {
    put(cli, digit + std::string("1000000"), "TODO Title");
    run_in_session(cli, {"show", digit + std::string("10")});
    run_as_user(cli, {"edit", digit + std::string("10"), "-p", "1"});
  }
  const std::string text = changes_text(cli);
  CHECK(std::ranges::count(text, '\n') == 12);
  CHECK(text.ends_with("  and 2 more\n"));
  // Those weren't named yet, so they come with the next message.
  CHECK(changes_text(cli) ==
        "Changed since you last saw them; jr show has the details:\n"
        "  M10 TODO Title\n"
        "  N10 TODO Title\n");
  CHECK(changes_text(cli).empty());
}

TEST_CASE("changed items with long titles don't push out the others") {
  TestCli cli;
  for (const std::string id : {"A1", "B1", "C1", "D1", "E1"}) {
    put(cli, id + "000000", "TODO " + std::string(3000, 'x'));
    run_in_session(cli, {"show", id + "0"});
    run_as_user(cli, {"edit", id + "0", "-p", "1"});
  }
  const std::string text = changes_text(cli);
  CHECK(std::ranges::count(text, '\n') == 6);
  CHECK(text.find("  E10 TODO xxx") != std::string::npos);
  CHECK(text.size() < 1200);
}

TEST_CASE("the hook uses JR_SESSION if it's set, like the other commands") {
  TestCli cli;
  put(cli, "A1000000", "TODO First");
  cli.invocation.env["JR_SESSION"] = "mine";
  CHECK(cli.run({"show", "A10"}).exit_code == ExitCode::success);
  cli.invocation.env.erase("JR_SESSION");
  run_as_user(cli, {"comment", "A10", "Hello"});
  CHECK(changes_text(cli).empty()); // session "s" never saw it

  cli.invocation.env["JR_SESSION"] = "mine";
  CHECK_FALSE(changes_text(cli).empty());
  CHECK(changes_text(cli).empty());
}

TEST_CASE("items that are gone or can't be read don't count as changed") {
  TestCli cli;
  const std::filesystem::path items = StoreLayout(cli.store()).items;
  put(cli, "A1000000", "TODO First");
  put(cli, "B1000000", "TODO Second");
  run_in_session(cli, {"show", "A10"});
  run_in_session(cli, {"show", "B10"});
  std::filesystem::remove(items / "A1000000.org");
  jumpring::write_file(items / "B1000000.org", "not an item\n");
  CHECK(changes_text(cli).empty());
}

TEST_CASE("a user's message in a session that saw nothing makes no store") {
  TestCli cli;
  CHECK(changes_text(cli).empty());
  CHECK_FALSE(std::filesystem::exists(StoreLayout(cli.store()).seen));
}

TEST_CASE("the claude translator tells Claude what changed") {
  TestCli cli;
  put(cli, "A1000000", "TODO First");
  run_in_session(cli, {"show", "A10"});
  run_as_user(cli, {"comment", "A10", "Hello"});
  const std::string input =
      R"({"hook_event_name":"UserPromptSubmit","session_id":"s","prompt":"Hi",)"
      R"("cwd":)" +
      json_string(cli.invocation.cwd.string()) + "}";
  const Output output = hook(cli, "claude", input);
  CHECK(text_at(output, {"hookSpecificOutput", "hookEventName"}) ==
        "UserPromptSubmit");
  CHECK(text_at(output, {"hookSpecificOutput", "additionalContext"})
            .ends_with("  A10 TODO First\n"));
  CHECK(hook(cli, "claude", input).out.empty());
}
