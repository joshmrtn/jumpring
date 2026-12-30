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

const char* const heading = "*** [2026-12-20 Sun 09:12]"; // TestCli's clock

std::filesystem::path item_file(const TestCli& cli) {
  return StoreLayout(cli.store()).items / "A4K7QZ2M.org";
}

std::string file_text(const TestCli& cli) {
  return jumpring::read_file(item_file(cli));
}

// Writes the file of A4K7QZ2M with `body` below the drawer, and returns its
// text.
std::string put_body(const TestCli& cli, const std::string& body) {
  const std::string text = put(cli, "A4K7QZ2M", "TODO Ship it") + body;
  jumpring::write_file(item_file(cli), text);
  return text;
}

// Comments on A4K7QZ2M, which must work without anything on stderr, and returns
// the new text of its file.
std::string commented(TestCli& cli, std::vector<std::string> args) {
  args.insert(args.begin(), {"comment", "A4K"});
  const Output output = cli.run(std::move(args));
  CHECK(output.out == "A4K TODO Ship it\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  return file_text(cli);
}

// The message of a command that must fail and leave A4K7QZ2M alone.
std::string refusal(TestCli& cli, std::vector<std::string> args,
                    ExitCode code = ExitCode::invalid) {
  const std::string before = file_text(cli);
  const Output output = cli.run(std::move(args));
  CHECK(output.out.empty());
  CHECK(output.exit_code == code);
  CHECK(file_text(cli) == before);
  return output.err;
}

} // namespace

TEST_CASE("comment adds a comment with the time, below those before") {
  TestCli cli;
  const std::string before = put_body(cli, "Text.\n** Plan\nMore.\n");
  const std::string first =
      before + "** Comments\n" + heading + "\nDid the first half\n";
  CHECK(commented(cli, {"Did the first half"}) == first);
  CHECK(commented(cli, {"Next: the rest"}) ==
        first + heading + "\nNext: the rest\n");
}

TEST_CASE("comment names the author if JR_AUTHOR is set") {
  TestCli cli;
  const std::string before = put_body(cli, "");
  cli.invocation.env["JR_AUTHOR"] = "claude";
  CHECK(commented(cli, {"Done"}) ==
        before + "** Comments\n" + heading + " claude\nDone\n");
}

TEST_CASE("comment takes the text from an argument, -d or stdin") {
  TestCli cli;
  cli.invocation.read_stdin = [] { return std::string("\n- a\r\n\r\n* b\n"); };
  const std::string start = std::string("** Comments\n") + heading + "\n";
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{{"-"}, {"-d", "-"}}) {
    const std::string before = put_body(cli, "");
    // A line that would be a heading gets a space in front.
    CHECK(commented(cli, args) == before + start + "- a\n\n * b\n");
  }
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{{"-d", "- a"}, {"--", "- a"}}) {
    const std::string before = put_body(cli, "");
    CHECK(commented(cli, args) == before + start + "- a\n");
  }
}

TEST_CASE("comment leaves everything else in the file as it is") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it"); // makes the directory
  const std::string before =
      "#+TODO: TODO | DONE DROPPED\r\n* TODO Ship it  :tag:\r\n"
      "SCHEDULED: <soon>\r\n:PROPERTIES:\r\n:JR_ID: A4K7QZ2M\r\n"
      ":Effort: 1h\r\n:END:\r\ncaf\xC3\xA9\r\n** Comments\r\n"
      "*** [2026-12-19 Sat 10:00] josh\r\nHi";
  jumpring::write_file(item_file(cli), before);
  CHECK(commented(cli, {"Hello"}) ==
        before + "\r\n" + heading + "\r\nHello\r\n");
}

TEST_CASE("comment goes above what a hand edit put below the comments") {
  TestCli cli;
  const std::string before =
      put_body(cli, std::string("** Comments\n") + heading + "\nHi\n");
  const std::string below = "** Plan\nText.\n";
  jumpring::write_file(item_file(cli), before + below);
  CHECK(commented(cli, {"Hello"}) == before + heading + "\nHello\n" + below);
}

TEST_CASE("comment works on finished items, notes and items on a cycle") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "DONE Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Test it", ":NEEDS:    A4K7QZ2M\n");
  put(cli, "C8RN3E2Y", "Finding", ":KIND:     note\n");
  for (const std::string id : {"A4K", "B7Q", "C8R"}) {
    CAPTURE(id);
    const Output output = cli.run({"comment", id, "Hi"});
    CHECK(output.err.empty());
    CHECK(output.exit_code == ExitCode::success);
  }
}

TEST_CASE("comment stores mentions as full IDs, and says what they are") {
  TestCli cli;
  put(cli, "B7QM2D9X", "TODO Test it");
  const std::string before = put_body(cli, "");
  const Output output = cli.run({"comment", "A4K", "Waits for #b7q."});
  CHECK(output.err == "#b7q -> B7Q TODO Test it\n");
  CHECK(output.exit_code == ExitCode::success);
  CHECK(file_text(cli) ==
        before + "** Comments\n" + heading + "\nWaits for #B7QM2D9X.\n");
  CHECK(refusal(cli, {"comment", "A4K", "See #ZZZ"}, ExitCode::not_found)
            .starts_with("error: can't save these mentions in the comment:"));
}

TEST_CASE("comment never goes into a second item in the file") {
  TestCli cli;
  put_body(cli, "Text.\n* TODO Other\n");
  CHECK(refusal(cli, {"comment", "A4K", "Hi"}) ==
        "error: can't save A4K7QZ2M: a new comment would go into what's at "
        "line 7: second top-level heading, after line 2: * TODO Other (add a "
        "star, or move it to an item of its own)\n");
  // With the comments above it, there's a place for a new one.
  const std::string before =
      put_body(cli, std::string("** Comments\n") + heading + "\nHi\n");
  jumpring::write_file(item_file(cli), before + "* TODO Other\n");
  CHECK(commented(cli, {"Hello"}) ==
        before + heading + "\nHello\n* TODO Other\n");
}

TEST_CASE("comment refuses arguments it can't use") {
  TestCli cli;
  put_body(cli, "");
  cli.invocation.read_stdin = [] {
    FAIL_CHECK("nobody asked for stdin");
    return std::string();
  };
  CHECK(refusal(cli, {"comment"})
            .starts_with("error: comment needs an ID: jr comment A4K"));
  CHECK(refusal(cli, {"comment", "", "Hi"})
            .starts_with("error: comment needs an ID: jr comment A4K"));
  CHECK(refusal(cli, {"comment", "A4K"}) ==
        "error: comment needs a text: jr comment A4K \"Did the first half\", "
        "or -d - to read it from stdin\n");
  CHECK(refusal(cli, {"comment", "A4K", "did", "it"}) ==
        "error: comment takes one text; put quotes around it if it has "
        "spaces\n");
  CHECK(refusal(cli, {"comment", "A4K", "Hi", "-d", "Hello"}) ==
        "error: comment takes one text, so it can't be used with -d too\n");
  CHECK(refusal(cli, {"comment", "A4K", " "}) ==
        "error: the comment is empty\n");
  CHECK(refusal(cli, {"comment", "ZZZ", "Hi"}, ExitCode::not_found) ==
        "error: no item has an ID that starts with \"ZZZ\"\n");
}

TEST_CASE("comment doesn't hold the lock while it waits for stdin") {
  TestCli cli;
  put_body(cli, "");
  cli.invocation.read_stdin = [&] {
    const std::filesystem::path lock = StoreLayout(cli.store()).lock;
    std::filesystem::create_directories(lock.parent_path());
    CHECK(jumpring::try_lock_file(lock));
    return std::string("Hi\n");
  };
  CHECK(commented(cli, {"-d", "-"}).ends_with(std::string(heading) + "\nHi\n"));
}
