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
  put(cli, "A48K7QZ2", "TODO [#A] Fix the login page");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":SUMMARY:  For the alerts\n");

  CHECK(done_well(cli, {"done", "A48"}) == "A48 DONE Fix the login page\n");
  CHECK(file_text(cli, "A48K7QZ2") == text("A48K7QZ2",
                                           "DONE [#A] Fix the login page",
                                           std::string("CLOSED: ") + now));

  CHECK(done_well(cli, {"drop", "#b7q"}) == "B7Q DROPPED For the alerts\n");
  CHECK(file_text(cli, "B7QM2D9X") == text("B7QM2D9X", "DROPPED Set up mail",
                                           std::string("CLOSED: ") + now,
                                           ":SUMMARY:  For the alerts\n"));
}

TEST_CASE("reopen restores the file as it was") {
  TestCli cli;
  const std::string todo = put(cli, "A48K7QZ2", "TODO Fix the login page");
  const std::string note = put(cli, "B7QM2D9X", "Finding", ":KIND:     note\n");
  for (const std::string command : {"done", "drop"}) {
    done_well(cli, {command, "A48"});
    CHECK(done_well(cli, {"reopen", "A48"}) == "A48 TODO Fix the login page\n");
    CHECK(file_text(cli, "A48K7QZ2") == todo);
  }
  CHECK(done_well(cli, {"drop", "B7Q"}) == "B7Q DROPPED Finding\n");
  CHECK(done_well(cli, {"reopen", "B7Q"}) == "B7Q note Finding\n");
  CHECK(file_text(cli, "B7QM2D9X") == note);
}

TEST_CASE("reopen keeps text that was written after the CLOSED date") {
  TestCli cli;
  put(cli, "A48K7QZ2", "DONE Title"); // makes the directory
  const std::string closed = std::string("CLOSED: ") + now;
  jumpring::write_file(
      item_file(cli, "A48K7QZ2"),
      text("A48K7QZ2", "DONE Title", closed + " thanks to Bob") + "Text.\n");
  done_well(cli, {"reopen", "A48"});
  CHECK(file_text(cli, "A48K7QZ2") ==
        text("A48K7QZ2", "TODO Title") + "thanks to Bob\nText.\n");
}

TEST_CASE("done says which CLOSED date it replaces if it can't read that") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Title"); // makes the directory
  jumpring::write_file(item_file(cli, "A48K7QZ2"),
                       text("A48K7QZ2", "TODO Title", "CLOSED: [later]"));
  CHECK(cli.run({"done", "A48"}).err ==
        "removed CLOSED [later], which jr couldn't read\n");
  CHECK(file_text(cli, "A48K7QZ2") ==
        text("A48K7QZ2", "DONE Title", std::string("CLOSED: ") + now));
}

TEST_CASE("reopen keeps text that would hide what follows") {
  TestCli cli;
  put(cli, "A48K7QZ2", "DONE Title");
  // On its own in the description, it would start a drawer.
  jumpring::write_file(item_file(cli, "A48K7QZ2"),
                       text("A48K7QZ2", "DONE Title",
                            std::string("CLOSED: ") + now + " :LOGBOOK:") +
                           "Text.\n:END:\n");
  done_well(cli, {"reopen", "A48"});
  CHECK(file_text(cli, "A48K7QZ2") ==
        text("A48K7QZ2", "TODO Title") +
            "After the date: :LOGBOOK:\nText.\n:END:\n");
}

TEST_CASE("a note without KIND gets it when it's dropped") {
  TestCli cli;
  put(cli, "A48K7QZ2", "Finding");
  done_well(cli, {"drop", "A48"});
  CHECK(done_well(cli, {"reopen", "A48"}) == "A48 note Finding\n");
}

TEST_CASE("changing the status leaves the rest of the file as it is") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Title");
  const std::string before = "#+TODO: TODO | DONE DROPPED\r\n* ";
  const std::string between = "  :tag:\r\nSCHEDULED: <2026-12-22 Tue>";
  const std::string after =
      "\r\n:PROPERTIES:\r\n:JR_ID: A48K7QZ2\r\n:Effort: 1h\r\n:END:\r\n"
      "caf\xC3\xA9\r\n** Comments\r\n*** [2026-12-19 Sat 10:00] josh\r\nHi";
  jumpring::write_file(item_file(cli, "A48K7QZ2"),
                       before + "TODO Title" + between + after);
  done_well(cli, {"done", "A48"});
  CHECK(file_text(cli, "A48K7QZ2") ==
        before + "DONE Title" + between + " CLOSED: " + now + after);
}

TEST_CASE(
    "a finished item keeps its CLOSED when it's done or dropped instead") {
  // As in org.
  TestCli cli;
  const std::string closed = "CLOSED: [2026-01-02 Fri 10:00]";
  put(cli, "A48K7QZ2", "DONE Title");
  jumpring::write_file(item_file(cli, "A48K7QZ2"),
                       text("A48K7QZ2", "DONE Title", closed));
  CHECK(done_well(cli, {"drop", "A48"}) == "A48 DROPPED Title\n");
  CHECK(file_text(cli, "A48K7QZ2") ==
        text("A48K7QZ2", "DROPPED Title", closed));
  CHECK(done_well(cli, {"done", "A48"}) == "A48 DONE Title\n");
  CHECK(file_text(cli, "A48K7QZ2") == text("A48K7QZ2", "DONE Title", closed));
}

TEST_CASE("nothing changes if the item already has the status") {
  TestCli cli;
  const std::vector<std::vector<std::string>> cases = {
      {"done", "DONE Title", "A48 DONE Title\n", "A48 is already done\n"},
      {"drop", "DROPPED Title", "A48 DROPPED Title\n",
       "A48 is already dropped\n"},
      {"reopen", "TODO Title", "A48 TODO Title\n", "A48 is already open\n"},
      {"reopen", "Title", "A48 note Title\n", "A48 is already open\n"},
  };
  for (const std::vector<std::string>& c : cases) {
    CAPTURE(c[1]);
    const std::string old = put(cli, "A48K7QZ2", c[1]);
    const Output output = cli.run({c[0], "A48"});
    CHECK(output.out == c[2]);
    CHECK(output.err == c[3]);
    CHECK(output.exit_code == ExitCode::success);
    CHECK(file_text(cli, "A48K7QZ2") == old);
  }
}

TEST_CASE("done refuses a note, and says how to retire it") {
  TestCli cli;
  const std::string note = put(cli, "A48K7QZ2", "Finding", ":KIND:     note\n");
  CHECK(failure(cli, {"done", "A48"}, ExitCode::invalid) ==
        "error: A48 is a note, so it can't be done; to retire it: "
        "jr drop A48\n");
  CHECK(file_text(cli, "A48K7QZ2") == note);
}

TEST_CASE("reopen repairs a note that's marked as done") {
  TestCli cli;
  put(cli, "A48K7QZ2", "DONE Finding", ":KIND:     note\n");
  CHECK(done_well(cli, {"reopen", "A48"}) == "A48 note Finding\n");
  CHECK(file_text(cli, "A48K7QZ2") ==
        text("A48K7QZ2", "Finding", "", ":KIND:     note\n"));
}

TEST_CASE("done refuses an item that repeats, but drop doesn't") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Water the plants");
  const std::string sched = "SCHEDULED: <2026-12-20 Sun +1w>";
  const std::string todo = text("A48K7QZ2", "TODO Water the plants", sched);
  jumpring::write_file(item_file(cli, "A48K7QZ2"), todo);
  CHECK(failure(cli, {"done", "A48"}, ExitCode::invalid) ==
        "error: A48 repeats, and jr can't move its date yet; mark it as done "
        "in Emacs, or stop it for good: jr drop A48\n");
  CHECK(file_text(cli, "A48K7QZ2") == todo);

  done_well(cli, {"drop", "A48"});
  CHECK(file_text(cli, "A48K7QZ2") == text("A48K7QZ2",
                                           "DROPPED Water the plants",
                                           sched + " CLOSED: " + now));
  done_well(cli, {"reopen", "A48"});
  CHECK(file_text(cli, "A48K7QZ2") == todo);
}

TEST_CASE("done warns about what the item still needs") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QM2D9X C2MZZZZZ\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put(cli, "C2MZZZZZ", "DONE Pick a name");
  const Output output = cli.run({"done", "A48"});
  CHECK(output.out == "A48 DONE Ship it\n");
  CHECK(output.err ==
        "warning: done, but still needs B7QM2D9X, which is open (run: jr dep "
        "A48K7QZ2 rm B7QM2D9X, or: jr reopen A48K7QZ2)\n");
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("a warning about another item names it") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Set up mail");
  put(cli, "B7QM2D9X", "TODO Ship it", ":NEEDS:    A48K7QZ2\n");
  put(cli, "C2MZZZZZ", "DONE Test it", ":NEEDS:    A48K7QZ2\n");
  CHECK(cli.run({"drop", "A48"}).err ==
        "warning: B7QM2D9X: needs A48K7QZ2, which is dropped (run: jr dep "
        "B7QM2D9X rm A48K7QZ2)\n");
  CHECK(cli.run({"reopen", "A48"}).err ==
        "warning: C2MZZZZZ: done, but still needs A48K7QZ2, which is open "
        "(run: jr dep C2MZZZZZ rm A48K7QZ2, or: jr reopen C2MZZZZZ)\n");
}

TEST_CASE("a done item no longer blocks others") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Set up mail");
  put(cli, "B7QM2D9X", "TODO Ship it", ":NEEDS:    A48K7QZ2\n");
  CHECK(cli.run({"ready"}).out.find("Ship it") == std::string::npos);
  done_well(cli, {"done", "A48"});
  CHECK(cli.run({"ready"}).out.find("Ship it") != std::string::npos);
}

TEST_CASE("the status of a damaged item can still be changed") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Title", ":NEEDS:    A48K7QZ2 D5NZZZZZ oops\n");
  CHECK(cli.run({"done", "A48"}).exit_code == ExitCode::success);
  CHECK(file_text(cli, "A48K7QZ2") ==
        text("A48K7QZ2", "DONE Title", std::string("CLOSED: ") + now,
             ":NEEDS:    A48K7QZ2 D5NZZZZZ oops\n"));
}

TEST_CASE("the status of an unreadable item can't be changed") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Title");
  jumpring::write_file(item_file(cli, "A48K7QZ2"), "no heading\n");
  for (const std::string command : {"done", "drop", "reopen"}) {
    CAPTURE(command);
    CHECK(failure(cli, {command, "A48"}, ExitCode::failed)
              .starts_with("error: can't read A48K7QZ2 as an item: "));
  }
  CHECK(file_text(cli, "A48K7QZ2") == "no heading\n");
}

TEST_CASE("done, drop and reopen need one ID") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Title");
  for (const std::string command : {"done", "drop", "reopen"}) {
    CAPTURE(command);
    CHECK(failure(cli, {command}, ExitCode::invalid)
              .starts_with("error: " + command + " needs an ID: jr " + command +
                           " A48 "));
    CHECK(failure(cli, {command, "A48", "B7Q"}, ExitCode::invalid) ==
          "error: " + command + " takes one ID\n");
    CHECK(failure(cli, {command, "B7Q"}, ExitCode::not_found) ==
          "error: no item has an ID that starts with \"B7Q\"\n");
  }
}
