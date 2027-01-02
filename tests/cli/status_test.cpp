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

const char* const now = "[2026-12-20 Sun 09:12]"; // TestCli's clock

std::filesystem::path item_file(const TestCli& cli, const std::string& id) {
  return StoreLayout(cli.store()).items / (id + ".org");
}

std::string file_text(const TestCli& cli, const std::string& id) {
  return jumpring::read_file(item_file(cli, id));
}

// The file that put() writes, with a planning line if `planning` isn't empty.
std::string text(const std::string& id, const std::string& heading,
                 const std::string& planning = "",
                 const std::string& properties = "") {
  return "#+TODO: TODO | DONE DROPPED\n* " + heading + "\n" +
         (planning.empty() ? "" : planning + "\n") +
         ":PROPERTIES:\n:JR_ID:    " + id + "\n" + properties + ":END:\n";
}

// The stdout of a command that must work, without anything on stderr.
std::string done_well(TestCli& cli, std::vector<std::string> args) {
  const Output output = cli.run(std::move(args));
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  return output.out;
}

// The message of a command that must fail with this exit code.
std::string failure(TestCli& cli, std::vector<std::string> args,
                    ExitCode code) {
  const Output output = cli.run(std::move(args));
  CHECK(output.out.empty());
  CHECK(output.exit_code == code);
  return output.err;
}

} // namespace

TEST_CASE("done and drop change the keyword and record when") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO [#A] Fix the login page");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":SUMMARY:  For the alerts\n");

  CHECK(done_well(cli, {"done", "A4K"}) == "A4K DONE Fix the login page\n");
  CHECK(file_text(cli, "A4K7QZ2M") == text("A4K7QZ2M",
                                           "DONE [#A] Fix the login page",
                                           std::string("CLOSED: ") + now));

  CHECK(done_well(cli, {"drop", "#b7q"}) == "B7Q DROPPED Set up mail\n");
  CHECK(file_text(cli, "B7QM2D9X") == text("B7QM2D9X", "DROPPED Set up mail",
                                           std::string("CLOSED: ") + now,
                                           ":SUMMARY:  For the alerts\n"));
}

TEST_CASE("reopen restores the file as it was") {
  TestCli cli;
  const std::string todo = put(cli, "A4K7QZ2M", "TODO Fix the login page");
  const std::string note = put(cli, "B7QM2D9X", "Finding", ":KIND:     note\n");
  for (const std::string command : {"done", "drop"}) {
    done_well(cli, {command, "A4K"});
    CHECK(done_well(cli, {"reopen", "A4K"}) == "A4K TODO Fix the login page\n");
    CHECK(file_text(cli, "A4K7QZ2M") == todo);
  }
  CHECK(done_well(cli, {"drop", "B7Q"}) == "B7Q DROPPED Finding\n");
  CHECK(done_well(cli, {"reopen", "B7Q"}) == "B7Q note Finding\n");
  CHECK(file_text(cli, "B7QM2D9X") == note);
}

TEST_CASE("reopen keeps text that was written after the CLOSED date") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "DONE Title"); // makes the directory
  const std::string closed = std::string("CLOSED: ") + now;
  jumpring::write_file(
      item_file(cli, "A4K7QZ2M"),
      text("A4K7QZ2M", "DONE Title", closed + " thanks to Bob") + "Text.\n");
  done_well(cli, {"reopen", "A4K"});
  CHECK(file_text(cli, "A4K7QZ2M") ==
        text("A4K7QZ2M", "TODO Title") + "thanks to Bob\nText.\n");
}

TEST_CASE("done says which CLOSED date it replaces if it can't read that") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title"); // makes the directory
  jumpring::write_file(item_file(cli, "A4K7QZ2M"),
                       text("A4K7QZ2M", "TODO Title", "CLOSED: [later]"));
  CHECK(cli.run({"done", "A4K"}).err ==
        "removed CLOSED [later], which jr couldn't read\n");
  CHECK(file_text(cli, "A4K7QZ2M") ==
        text("A4K7QZ2M", "DONE Title", std::string("CLOSED: ") + now));
}

TEST_CASE("reopen keeps text that would hide what follows") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "DONE Title");
  // On its own in the description, it would start a drawer.
  jumpring::write_file(item_file(cli, "A4K7QZ2M"),
                       text("A4K7QZ2M", "DONE Title",
                            std::string("CLOSED: ") + now + " :LOGBOOK:") +
                           "Text.\n:END:\n");
  done_well(cli, {"reopen", "A4K"});
  CHECK(file_text(cli, "A4K7QZ2M") ==
        text("A4K7QZ2M", "TODO Title") +
            "After the date: :LOGBOOK:\nText.\n:END:\n");
}

TEST_CASE("a note without KIND gets it when it's dropped") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "Finding");
  done_well(cli, {"drop", "A4K"});
  CHECK(done_well(cli, {"reopen", "A4K"}) == "A4K note Finding\n");
}

TEST_CASE("changing the status leaves the rest of the file as it is") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title");
  const std::string before = "#+TODO: TODO | DONE DROPPED\r\n* ";
  const std::string between = "  :tag:\r\nSCHEDULED: <2026-12-22 Tue>";
  const std::string after =
      "\r\n:PROPERTIES:\r\n:JR_ID: A4K7QZ2M\r\n:Effort: 1h\r\n:END:\r\n"
      "caf\xC3\xA9\r\n** Comments\r\n*** [2026-12-19 Sat 10:00] josh\r\nHi";
  jumpring::write_file(item_file(cli, "A4K7QZ2M"),
                       before + "TODO Title" + between + after);
  done_well(cli, {"done", "A4K"});
  CHECK(file_text(cli, "A4K7QZ2M") ==
        before + "DONE Title" + between + " CLOSED: " + now + after);
}

TEST_CASE(
    "a finished item keeps its CLOSED when it's done or dropped instead") {
  // As in org.
  TestCli cli;
  const std::string closed = "CLOSED: [2026-01-02 Fri 10:00]";
  put(cli, "A4K7QZ2M", "DONE Title");
  jumpring::write_file(item_file(cli, "A4K7QZ2M"),
                       text("A4K7QZ2M", "DONE Title", closed));
  CHECK(done_well(cli, {"drop", "A4K"}) == "A4K DROPPED Title\n");
  CHECK(file_text(cli, "A4K7QZ2M") ==
        text("A4K7QZ2M", "DROPPED Title", closed));
  CHECK(done_well(cli, {"done", "A4K"}) == "A4K DONE Title\n");
  CHECK(file_text(cli, "A4K7QZ2M") == text("A4K7QZ2M", "DONE Title", closed));
}

TEST_CASE("nothing changes if the item already has the status") {
  TestCli cli;
  const std::vector<std::vector<std::string>> cases = {
      {"done", "DONE Title", "A4K DONE Title\n", "A4K is already done\n"},
      {"drop", "DROPPED Title", "A4K DROPPED Title\n",
       "A4K is already dropped\n"},
      {"reopen", "TODO Title", "A4K TODO Title\n", "A4K is already open\n"},
      {"reopen", "Title", "A4K note Title\n", "A4K is already open\n"},
  };
  for (const std::vector<std::string>& c : cases) {
    CAPTURE(c[1]);
    const std::string old = put(cli, "A4K7QZ2M", c[1]);
    const Output output = cli.run({c[0], "A4K"});
    CHECK(output.out == c[2]);
    CHECK(output.err == c[3]);
    CHECK(output.exit_code == ExitCode::success);
    CHECK(file_text(cli, "A4K7QZ2M") == old);
  }
}

TEST_CASE("done refuses a note, and says how to retire it") {
  TestCli cli;
  const std::string note = put(cli, "A4K7QZ2M", "Finding", ":KIND:     note\n");
  CHECK(failure(cli, {"done", "A4K"}, ExitCode::invalid) ==
        "error: A4K is a note, so it can't be done; to retire it: "
        "jr drop A4K\n");
  CHECK(file_text(cli, "A4K7QZ2M") == note);
}

TEST_CASE("reopen repairs a note that's marked as done") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "DONE Finding", ":KIND:     note\n");
  CHECK(done_well(cli, {"reopen", "A4K"}) == "A4K note Finding\n");
  CHECK(file_text(cli, "A4K7QZ2M") ==
        text("A4K7QZ2M", "Finding", "", ":KIND:     note\n"));
}

TEST_CASE("done refuses an item that repeats, but drop doesn't") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Water the plants");
  const std::string sched = "SCHEDULED: <2026-12-20 Sun +1w>";
  const std::string todo = text("A4K7QZ2M", "TODO Water the plants", sched);
  jumpring::write_file(item_file(cli, "A4K7QZ2M"), todo);
  CHECK(failure(cli, {"done", "A4K"}, ExitCode::invalid) ==
        "error: A4K repeats, and jr can't move its date yet; mark it as done "
        "in Emacs, or stop it for good: jr drop A4K\n");
  CHECK(file_text(cli, "A4K7QZ2M") == todo);

  done_well(cli, {"drop", "A4K"});
  CHECK(file_text(cli, "A4K7QZ2M") == text("A4K7QZ2M",
                                           "DROPPED Water the plants",
                                           sched + " CLOSED: " + now));
  done_well(cli, {"reopen", "A4K"});
  CHECK(file_text(cli, "A4K7QZ2M") == todo);
}

TEST_CASE("done warns about what the item still needs") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QM2D9X C2MZZZZZ\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put(cli, "C2MZZZZZ", "DONE Pick a name");
  const Output output = cli.run({"done", "A4K"});
  CHECK(output.out == "A4K DONE Ship it\n");
  CHECK(output.err ==
        "warning: done, but still needs B7QM2D9X, which is open (run: jr dep "
        "A4K7QZ2M rm B7QM2D9X, or: jr reopen A4K7QZ2M)\n");
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("a warning about another item names it") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Set up mail");
  put(cli, "B7QM2D9X", "TODO Ship it", ":NEEDS:    A4K7QZ2M\n");
  put(cli, "C2MZZZZZ", "DONE Test it", ":NEEDS:    A4K7QZ2M\n");
  CHECK(cli.run({"drop", "A4K"}).err ==
        "warning: B7QM2D9X: needs A4K7QZ2M, which is dropped (run: jr dep "
        "B7QM2D9X rm A4K7QZ2M)\n");
  CHECK(cli.run({"reopen", "A4K"}).err ==
        "warning: C2MZZZZZ: done, but still needs A4K7QZ2M, which is open "
        "(run: jr dep C2MZZZZZ rm A4K7QZ2M, or: jr reopen C2MZZZZZ)\n");
}

TEST_CASE("a done item no longer blocks others") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Set up mail");
  put(cli, "B7QM2D9X", "TODO Ship it", ":NEEDS:    A4K7QZ2M\n");
  CHECK(cli.run({"ready"}).out.find("Ship it") == std::string::npos);
  done_well(cli, {"done", "A4K"});
  CHECK(cli.run({"ready"}).out.find("Ship it") != std::string::npos);
}

TEST_CASE("the status of a damaged item can still be changed") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title", ":NEEDS:    A4K7QZ2M D5NZZZZZ oops\n");
  CHECK(cli.run({"done", "A4K"}).exit_code == ExitCode::success);
  CHECK(file_text(cli, "A4K7QZ2M") ==
        text("A4K7QZ2M", "DONE Title", std::string("CLOSED: ") + now,
             ":NEEDS:    A4K7QZ2M D5NZZZZZ oops\n"));
}

TEST_CASE("the status of an unreadable item can't be changed") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title");
  jumpring::write_file(item_file(cli, "A4K7QZ2M"), "no heading\n");
  for (const std::string command : {"done", "drop", "reopen"}) {
    CAPTURE(command);
    CHECK(failure(cli, {command, "A4K"}, ExitCode::failed)
              .starts_with("error: can't read A4K7QZ2M as an item: "));
  }
  CHECK(file_text(cli, "A4K7QZ2M") == "no heading\n");
}

TEST_CASE("done, drop and reopen need one ID") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title");
  for (const std::string command : {"done", "drop", "reopen"}) {
    CAPTURE(command);
    CHECK(failure(cli, {command}, ExitCode::invalid)
              .starts_with("error: " + command + " needs an ID: jr " + command +
                           " A4K "));
    CHECK(failure(cli, {command, "A4K", "B7Q"}, ExitCode::invalid) ==
          "error: " + command + " takes one ID\n");
    CHECK(failure(cli, {command, "B7Q"}, ExitCode::not_found) ==
          "error: no item has an ID that starts with \"B7Q\"\n");
  }
}

TEST_CASE("done expands the short mentions in the item, and says so") {
  TestCli cli;
  const std::string before = put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  jumpring::write_file(item_file(cli, "A4K7QZ2M"), before + "See #b7q, #perf");

  const Output output = cli.run({"done", "A4K"});
  CHECK(output.out == "A4K DONE Ship it\n");
  CHECK(output.err == "#b7q -> B7Q TODO Set up mail\n");
  CHECK(output.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A4K7QZ2M") ==
        text("A4K7QZ2M", "DONE Ship it", std::string("CLOSED: ") + now) +
            "See #B7QM2D9X, #perf");
}

TEST_CASE("done, drop and reopen add a comment with -c") {
  TestCli cli;
  cli.invocation.env["JR_AUTHOR"] = "alice";
  const std::string comments =
      "** Comments\n*** [2026-12-20 Sun 09:12] alice\n";
  const std::string closed = std::string("CLOSED: ") + now;
  put(cli, "A4K7QZ2M", "TODO Title");
  CHECK(done_well(cli, {"done", "A4K", "-c", "In version 2"}) ==
        "A4K DONE Title\n");
  CHECK(file_text(cli, "A4K7QZ2M") ==
        text("A4K7QZ2M", "DONE Title", closed) + comments + "In version 2\n");

  put(cli, "B7QM2D9X", "TODO Title");
  CHECK(done_well(cli, {"drop", "-c", "Not worth it", "B7Q"}) ==
        "B7Q DROPPED Title\n");
  CHECK(file_text(cli, "B7QM2D9X") ==
        text("B7QM2D9X", "DROPPED Title", closed) + comments +
            "Not worth it\n");
  CHECK(done_well(cli, {"reopen", "B7Q", "-c", "It is after all"}) ==
        "B7Q TODO Title\n");
  CHECK(file_text(cli, "B7QM2D9X").ends_with("\nIt is after all\n"));
  CHECK(file_text(cli, "B7QM2D9X").find("Not worth it") != std::string::npos);
}

TEST_CASE("edit adds a comment with -c, alone or with other changes") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title");
  CHECK(done_well(cli, {"edit", "A4K", "--note", "-c", "Only to know"}) ==
        "A4K note Title\n");
  CHECK(file_text(cli, "A4K7QZ2M").ends_with("\nOnly to know\n"));
  // Even if there's nothing else to change. And none is a text like any other.
  done_well(cli, {"edit", "A4K", "--note", "-c", "none"});
  CHECK(file_text(cli, "A4K7QZ2M").ends_with("\nnone\n"));
  done_well(cli, {"edit", "A4K", "-c", "Alone"});
  CHECK(file_text(cli, "A4K7QZ2M").ends_with("\nAlone\n"));
}

TEST_CASE("-c reads stdin for -, and its mentions are expanded") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title");
  put(cli, "B7QM2D9X", "TODO Other");
  cli.invocation.read_stdin = [] { return std::string("See #B7Q\nBye\n"); };
  const Output output = cli.run({"done", "A4K", "-c", "-"});
  CHECK(output.exit_code == ExitCode::success);
  CHECK(output.err == "#B7Q -> B7Q TODO Other\n");
  CHECK(file_text(cli, "A4K7QZ2M").ends_with("\nSee #B7QM2D9X\nBye\n"));
  CHECK(
      failure(cli, {"edit", "A4K", "-d", "-", "-c", "-"}, ExitCode::invalid) ==
      "error: only one of -d and -c can read stdin\n");
}

TEST_CASE("a comment isn't lost if the item already has the status") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "DONE Title");
  const Output output = cli.run({"done", "A4K", "-c", "In version 2"});
  CHECK(output.exit_code == ExitCode::success);
  CHECK(output.out == "A4K DONE Title\n");
  CHECK(output.err == "A4K is already done; added the comment\n");
  CHECK(file_text(cli, "A4K7QZ2M").ends_with("\nIn version 2\n"));
}

TEST_CASE("nothing is changed if the comment or the status is refused") {
  TestCli cli;
  const std::string todo = put(cli, "A4K7QZ2M", "TODO Title");
  for (const std::string command : {"done", "drop", "edit"}) {
    CAPTURE(command);
    CHECK_FALSE(
        failure(cli, {command, "A4K", "-c", ""}, ExitCode::invalid).empty());
  }
  CHECK(file_text(cli, "A4K7QZ2M") == todo);
  const std::string note = put(cli, "B7QM2D9X", "Title", ":KIND:     note\n");
  CHECK_FALSE(
      failure(cli, {"done", "B7Q", "-c", "Hi"}, ExitCode::invalid).empty());
  CHECK(file_text(cli, "B7QM2D9X") == note);
}

TEST_CASE("a comment changes nothing else if the status stays the same") {
  TestCli cli;
  // As after changing the keyword by hand.
  const std::string before =
      text("A4K7QZ2M", "TODO Title", "CLOSED: [2026-12-01 Tue 08:00]");
  put(cli, "A4K7QZ2M", "TODO Title");
  jumpring::write_file(item_file(cli, "A4K7QZ2M"), before);
  const Output output = cli.run({"reopen", "A4K", "-c", "Hi"});
  CHECK(output.exit_code == ExitCode::success);
  CHECK(output.err == "A4K is already open; added the comment\n");
  CHECK(file_text(cli, "A4K7QZ2M").starts_with(before + "** Comments\n"));
}
