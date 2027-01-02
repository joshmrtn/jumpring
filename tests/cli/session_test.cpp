#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "test_cli.hpp"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using jumpring::ExitCode;
using jumpring::Output;
using jumpring::StoreLayout;

namespace {

// A repo with the file "a", and a session that works in it.
struct Session {
  TestCli cli;
  Session() {
    cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"a"});
    cli.invocation.root_commits = [](const std::filesystem::path&) {
      return std::vector{std::string(40, 'a')};
    };
    cli.invocation.env["JR_SESSION"] = "mine";
    put(cli, "A1000000", "TODO Title", ":PROJECT:  webapp\n:FILES:    a\n");
    put(cli, "B1000000", "TODO Other", ":PROJECT:  webapp\n");
  }

  // Runs a command, which must work, and returns what it prints.
  std::string run(std::vector<std::string> args) {
    const Output output = cli.run(std::move(args));
    CHECK(output.err == "");
    CHECK(output.exit_code == ExitCode::success);
    return output.out;
  }

  // The same, but outside of any session.
  void run_as_user(std::vector<std::string> args) {
    const jumpring::Environment env = cli.invocation.env;
    cli.invocation.env.erase("JR_SESSION");
    cli.invocation.env.erase("CLAUDE_CODE_SESSION_ID");
    run(std::move(args));
    cli.invocation.env = env;
  }

  // Whether the session is shown what's attached to "a".
  bool is_shown(const std::string& key = "mine") {
    return !run({"about", "a", "--once", key}).empty();
  }
};

} // namespace

TEST_CASE("a session isn't shown its own changes") {
  Session session;
  REQUIRE(session.is_shown());
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{{"comment", "A10", "Hello"},
                                             {"edit", "A10", "-p", "1"},
                                             {"dep", "A10", "needs", "B10"},
                                             {"dep", "A10", "rm", "B10"},
                                             {"done", "A10"},
                                             {"reopen", "A10"}}) {
    CAPTURE(args.front());
    session.run(args);
    CHECK_FALSE(session.is_shown());
  }
  // Another session still is.
  CHECK(session.is_shown("other"));
}

TEST_CASE("a session is shown what others change") {
  Session session;
  REQUIRE(session.is_shown());
  session.run_as_user({"comment", "A10", "Hello"});
  CHECK(session.is_shown());
  CHECK_FALSE(session.is_shown());
}

TEST_CASE("a session's own change doesn't hide one by others before it") {
  Session session;
  REQUIRE(session.is_shown());
  session.run_as_user({"comment", "A10", "Hello"});
  session.run({"edit", "A10", "-p", "1"});
  CHECK(session.is_shown());
  CHECK_FALSE(session.is_shown());
}

TEST_CASE("changing an item that a session never saw doesn't hide it") {
  Session session;
  session.run({"edit", "A10", "-p", "1"});
  CHECK(session.is_shown());
}

TEST_CASE("a session has seen the items it adds") {
  Session session;
  REQUIRE(session.is_shown());
  session.run({"add", "New", "--file", "a"});
  CHECK_FALSE(session.is_shown());
  session.run_as_user({"add", "Newer", "--file", "a"});
  CHECK(session.is_shown());
}

TEST_CASE("a session has seen the items that jr show printed") {
  Session session;
  CHECK_FALSE(session.cli.run_unprinted({"show", "A10"}).out.empty());
  SUBCASE("printed") {
    session.run({"show", "A10"});
    CHECK_FALSE(session.is_shown());
  }
  SUBCASE("printing failed") { CHECK(session.is_shown()); }
  SUBCASE("only to the user") {
    session.run_as_user({"show", "A10"});
    CHECK(session.is_shown());
  }
}

TEST_CASE("a session is JR_SESSION, or else Claude Code's") {
  Session session;
  jumpring::Environment& env = session.cli.invocation.env;
  env["CLAUDE_CODE_SESSION_ID"] = "claude";
  session.run({"show", "A10"});
  CHECK_FALSE(session.is_shown("mine"));

  env["JR_SESSION"] = "";
  session.run({"show", "A10"});
  CHECK_FALSE(session.is_shown("claude"));
  CHECK(session.is_shown("other"));
}

TEST_CASE("at a terminal, only JR_SESSION makes a session") {
  Session session;
  jumpring::Invocation& invocation = session.cli.invocation;
  invocation.env.erase("JR_SESSION");
  invocation.env["CLAUDE_CODE_SESSION_ID"] = "claude";
  REQUIRE(session.is_shown("claude"));

  // A user in a terminal that the agent started: it has the agent's variables.
  SUBCASE("stdin") { invocation.stdin_is_terminal = true; }
  SUBCASE("stdout") { invocation.stdout_is_terminal = true; }
  session.run({"comment", "A10", "Hello"});
  CHECK(session.is_shown("claude"));

  invocation.env["JR_SESSION"] = "claude";
  session.run({"comment", "A10", "Hello"});
  CHECK_FALSE(session.is_shown("claude"));
}

TEST_CASE("outside of a session, nothing is kept about what was seen") {
  Session session;
  session.run_as_user({"add", "New", "--file", "a"});
  session.run_as_user({"show", "A10"});
  session.run_as_user({"comment", "A10", "Hello"});
  CHECK_FALSE(std::filesystem::exists(StoreLayout(session.cli.store()).seen));
}

TEST_CASE("a change is saved even if the session can't be updated") {
  Session session;
  // A file where the directory should be.
  jumpring::write_file(StoreLayout(session.cli.store()).seen, "");
  session.run({"comment", "A10", "Hello"});
  CHECK(session.run({"show", "A10"}).find("Hello") != std::string::npos);
}
