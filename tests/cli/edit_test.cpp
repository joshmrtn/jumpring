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

std::filesystem::path item_file(const TestCli& cli, const std::string& id) {
  return StoreLayout(cli.store()).items / (id + ".org");
}

std::string file_text(const TestCli& cli, const std::string& id) {
  return jumpring::read_file(item_file(cli, id));
}

// Edits A48K7QZ2, which must work without anything on stderr, and returns the
// new text of its file.
std::string edited(TestCli& cli, std::vector<std::string> flags) {
  flags.insert(flags.begin(), {"edit", "A48"});
  const Output output = cli.run(std::move(flags));
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  return file_text(cli, "A48K7QZ2");
}

// The message of an edit of A48K7QZ2 that must fail and leave the file alone.
std::string refusal(TestCli& cli, std::vector<std::string> flags,
                    ExitCode code = ExitCode::invalid) {
  const std::string before = file_text(cli, "A48K7QZ2");
  flags.insert(flags.begin(), {"edit", "A48"});
  const Output output = cli.run(std::move(flags));
  CHECK(output.out.empty());
  CHECK(output.exit_code == code);
  CHECK(file_text(cli, "A48K7QZ2") == before);
  return output.err;
}

// The file that put() writes, with a planning line and text below the drawer.
std::string item_text(const std::string& heading, const std::string& planning,
                      const std::string& properties,
                      const std::string& body = "") {
  return "#+TODO: TODO | DONE DROPPED\n* " + heading + "\n" + planning +
         ":PROPERTIES:\n:JR_ID:    A48K7QZ2\n" + properties + ":END:\n" + body;
}

void put_text(const TestCli& cli, const std::string& text) {
  put(cli, "A48K7QZ2", "TODO Title"); // makes the directory
  jumpring::write_file(item_file(cli, "A48K7QZ2"), text);
}

} // namespace

TEST_CASE("edit changes what the flags name, and prints the item") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it");
  const Output output = cli.run({"edit", "#a48", "-t", " Ship 1.0 ", "-s",
                                 "The first release", "-d", "Tag it.", "-p",
                                 "1", "--sched", "+1d", "--due", "2027-01-04"});
  CHECK(output.out == "A48 TODO The first release\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A48K7QZ2") ==
        item_text("TODO [#A] Ship 1.0",
                  "SCHEDULED: <2026-12-21 Mon> DEADLINE: <2027-01-04 Mon>\n",
                  ":SUMMARY:  The first release\n", "Tag it.\n"));
}

TEST_CASE("edit with none clears a value") {
  TestCli cli;
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put_text(cli, item_text("TODO [#A] Ship it",
                          "SCHEDULED: <2026-12-21 Mon> DEADLINE: <2027-01-04 "
                          "Mon>\n",
                          ":SUMMARY:  Short\n:NEEDS:    B7QM2D9X\n:PROJECT:  "
                          "webapp\n",
                          "Text.\n** Comments\n*** [2026-12-20 Sun 09:12]\n"
                          "Hi.\n"));
  CHECK(
      edited(cli, {"-s", "none", "-d", "none", "-p", "none", "--sched", "none",
                   "--due", "none", "--needs", "none", "--proj", "none"}) ==
      item_text("TODO Ship it", "", "",
                "** Comments\n*** [2026-12-20 Sun 09:12]\nHi.\n"));
}

TEST_CASE("edit leaves everything else in the file as it is") {
  TestCli cli;
  const std::string start = "* TODO  Ship it  :tag:\r\n  :PROPERTIES:\r\n"
                            "  :JR_ID: A48K7QZ2\r\n  :summary: ";
  const std::string end = "\r\n  :Effort: 1h\r\n  :END:\r\ncaf\xC3\xA9";
  put_text(cli, start + "Old" + end);
  CHECK(edited(cli, {"-s", "New"}) == start + "New" + end);
}

TEST_CASE("edit says so if there's nothing to change") {
  TestCli cli;
  const std::string text = put(cli, "A48K7QZ2", "TODO Ship it");
  const Output output =
      cli.run({"edit", "A48", "-t", "Ship it", "--due", "none", "--todo"});
  CHECK(output.out == "A48 TODO Ship it\n");
  CHECK(output.err == "A48 is already like that\n");
  CHECK(output.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A48K7QZ2") == text);
}

TEST_CASE("edit refuses arguments it can't use") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it");
  CHECK(refusal(cli, {}) ==
        "error: edit needs a flag that says what to "
        "change, such as -p 1; jr edit --help lists them\n");
  CHECK(refusal(cli, {"-s", "new", "summary"}) == "error: edit takes one ID\n");
  CHECK(refusal(cli, {"-t", " "}) == "error: the title is empty\n");
  CHECK(refusal(cli, {"-t", "none"}) ==
        "error: a title can't be cleared; to retire the item: jr drop A48\n");
  CHECK(refusal(cli, {"-s", ""}) == "error: the summary is empty\n");
  CHECK(refusal(cli, {"-s", "a\nb"}) ==
        "error: the summary must be one line\n");
  CHECK(refusal(cli, {"-d", ""}) == "error: the description is empty\n");
  CHECK(refusal(cli, {"-p", "4"}) ==
        "error: -p must be 1, 2 or 3 (1 is the highest)\n");
  CHECK(refusal(cli, {"--note", "--todo"}) ==
        "error: --note and --todo can't be used together\n");
  CHECK(refusal(cli, {"-t", "Ship it :soon:"}).find("read back differently") !=
        std::string::npos);
  const Output output = cli.run({"edit", "-p", "1"});
  CHECK(output.err.starts_with("error: edit needs an ID: jr edit A48"));
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("edit doesn't hold the lock while it waits for stdin") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it");
  cli.invocation.read_stdin = [&] {
    const std::filesystem::path lock = StoreLayout(cli.store()).lock;
    std::filesystem::create_directories(lock.parent_path());
    CHECK(jumpring::try_lock_file(lock));
    return std::string("none\n");
  };
  // Only the argument itself can be the word none.
  CHECK(edited(cli, {"-d", "-"}).ends_with(":END:\nnone\n"));
}

TEST_CASE("edit -d never deletes a second item in the file") {
  TestCli cli;
  put_text(cli, item_text("TODO Ship it", "", "", "Text.\n* TODO Other\n"));
  CHECK(refusal(cli, {"-d", "New"}) ==
        "error: can't save A48K7QZ2: a new description would delete what's at "
        "line 7: second top-level heading, after line 2: * TODO Other (add a "
        "star, or move it to an item of its own)\n");
  CHECK(edited(cli, {"-p", "1"}) ==
        item_text("TODO [#A] Ship it", "", "", "Text.\n* TODO Other\n"));
}

TEST_CASE("edit keeps the repeater and delay of a date, as org does") {
  TestCli cli;
  // What org-schedule in Emacs 30.1 makes of the old date. A delay is lost
  // after a habit's repeater, and so is one for the first time only.
  const std::vector<std::pair<std::string, std::string>> dates = {
      {"09:00-10:30", ""}, {"09:00 +1w -3d", " +1w -3d"}, {"-3d", " -3d"},
      {"--3d", " --3d"},   {".+1d/3d -1d", " .+1d/3d"},   {"+1w --3d", " +1w"}};
  for (const auto& [old, kept] : dates) {
    CAPTURE(old);
    put_text(cli, item_text("TODO Water plants",
                            "SCHEDULED: <2026-12-20 Sun " + old + ">\n", ""));
    CHECK(edited(cli, {"--sched", "2027-01-04"}) ==
          item_text("TODO Water plants",
                    "SCHEDULED: <2027-01-04 Mon" + kept + ">\n", ""));
  }
}

TEST_CASE("edit with none says which values it can't read, so they stay") {
  TestCli cli;
  put(cli, "B7QM2D9X", "TODO Set up mail");
  const std::string text =
      item_text("TODO [#D] Ship it", "DEADLINE: <soon>\n", ":NEEDS:    oops\n");
  put_text(cli, text);
  const std::vector<std::string> none = {"edit",    "A48",  "-p",    "none",
                                         "--needs", "none", "--due", "none"};
  const Output same = cli.run(none);
  CHECK(same.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A48K7QZ2") == text);
  CHECK(same.err.starts_with("A48 is already like that\nwarning: line 2: "));
  for (const std::string value : {"[#D]", "<soon>", "oops"}) {
    CAPTURE(value);
    CHECK(same.err.find(value) != std::string::npos);
  }
  // Also if something else did change.
  const Output changed =
      cli.run({"edit", "A48", "--due", "none", "--sched", "2027-01-04"});
  CHECK(changed.err.find("<soon>") != std::string::npos);
  // Without none, that's left to jr check.
  CHECK(cli.run({"edit", "A48", "-s", "Short"}).err.empty());
}

TEST_CASE("edit replaces a date that can't be read") {
  TestCli cli;
  put_text(cli, item_text("TODO Ship it", "DEADLINE: <soon>\n", ""));
  CHECK(edited(cli, {"--due", "2027-01-04"}) ==
        item_text("TODO Ship it", "DEADLINE: <2027-01-04 Mon>\n", ""));
}

TEST_CASE("edit gives a title to an item without one") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO");
  CHECK(edited(cli, {"-t", "Ship it"}) == item_text("TODO Ship it", "", ""));
}

TEST_CASE("edit --needs replaces the whole list") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QM2D9X D5NZZZZZ\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put(cli, "C2MZZZZZ", "TODO Pick a name");
  CHECK(edited(cli, {"--needs", "C2M", "--needs", "b7q", "--needs", "C2M"}) ==
        item_text("TODO Ship it", "", ":NEEDS:    C2MZZZZZ B7QM2D9X\n"));
  CHECK(refusal(cli, {"--needs", "none", "--needs", "B7Q"}) ==
        "error: --needs none means no dependencies, so it can't be used with "
        "an ID\n");
  CHECK(refusal(cli, {"--needs", "E6P"}, ExitCode::not_found) ==
        "error: no item has an ID that starts with \"E6P\"\n");
  CHECK(refusal(cli, {"--needs", "A48"}) ==
        "error: can't save this:\n"
        "  needs A48K7QZ2, which is the item itself\n");
}

TEST_CASE("edit --needs names the stored dependencies of a cycle") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    A48K7QZ2\n");
  put(cli, "C2MZZZZZ", "TODO Pick a name");
  CHECK(refusal(cli, {"--needs", "C2M", "--needs", "B7Q"}) ==
        "error: this would be a cycle: A48 -> B7Q -> A48; first run: "
        "jr dep B7Q rm A48\n");
}

TEST_CASE("edit isn't stopped by a cycle that was there before") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    A48K7QZ2\n");
  put(cli, "C2MZZZZZ", "TODO Pick a name");
  CHECK(edited(cli, {"--needs", "B7Q", "--needs", "C2M"}) ==
        item_text("TODO Ship it", "", ":NEEDS:    B7QM2D9X C2MZZZZZ\n"));
  CHECK(edited(cli, {"--needs", "none"}) == item_text("TODO Ship it", "", ""));
}

TEST_CASE("edit --proj replaces the projects by others that exist") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it", ":PROJECT:  gone\n");
  jumpring::write_file(StoreLayout(cli.store()).projects,
                       "- webapp :: " + std::string(40, 'a') +
                           "\n- infra :: " + std::string(40, 'b') + "\n");
  // A project that the item is in already can stay, even an unknown one.
  CHECK(edited(cli, {"--proj", "webapp", "--proj", "gone"}) ==
        item_text("TODO Ship it", "", ":PROJECT:  webapp gone\n"));
  CHECK(edited(cli, {"--proj", "infra"}) ==
        item_text("TODO Ship it", "", ":PROJECT:  infra\n"));
  CHECK(refusal(cli, {"--proj", "gone"})
            .starts_with("error: there's no project called \"gone\""));
  CHECK(edited(cli, {"--global"}) == item_text("TODO Ship it", "", ""));
}

TEST_CASE("edit turns a TODO into a note and back") {
  TestCli cli;
  const std::string todo = put(cli, "A48K7QZ2", "TODO Ship it");
  CHECK(edited(cli, {"--note"}) ==
        item_text("Ship it", "", ":KIND:     note\n"));
  CHECK(edited(cli, {"--todo"}) == todo);
}

TEST_CASE("edit turns a dropped TODO into a dropped note and back") {
  TestCli cli;
  const std::string closed = "CLOSED: [2026-12-20 Sun 09:12]\n";
  const std::string todo = item_text("DROPPED Ship it", closed, "");
  put_text(cli, todo);
  CHECK(edited(cli, {"--note"}) ==
        item_text("DROPPED Ship it", closed, ":KIND:     note\n"));
  CHECK(edited(cli, {"--todo"}) == todo);
}

TEST_CASE("edit --note refuses what can't be a note") {
  TestCli cli;
  put(cli, "A48K7QZ2", "DONE Ship it");
  CHECK(refusal(cli, {"--note"}) == "error: A48 is done, and a note can't be; "
                                    "first run: jr reopen A48\n");
  put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put(cli, "C2MZZZZZ", "TODO Pick a name", ":NEEDS:    A48K7QZ2\n");
  // One error is about another item.
  CHECK(refusal(cli, {"--note"}) ==
        "error: can't save this:\n"
        "  C2MZZZZZ: needs A48K7QZ2, a note, which is never done\n"
        "  needs B7QM2D9X, but a note can't need anything\n");
}

TEST_CASE("edit --note removes the date a note was closed, as reopen does") {
  TestCli cli;
  put_text(cli, item_text("DONE Finding", "CLOSED: [2026-12-20 Sun 09:12]\n",
                          ":KIND:     note\n"));
  CHECK(edited(cli, {"--note"}) ==
        item_text("Finding", "", ":KIND:     note\n"));
}

TEST_CASE("edit -d explains why text can't go below a log note") {
  TestCli cli;
  const std::string note =
      "- Note taken on [2026-12-20 Sun 09:12] \\\\\n  Hi\n";
  put_text(cli, item_text("TODO Ship it", "", "", note));
  CHECK(refusal(cli, {"-d", "* one"})
            .find("or, below a log note, with a "
                  "space or a star") != std::string::npos);
  CHECK(edited(cli, {"-d", "- one"}) ==
        item_text("TODO Ship it", "", "", note + "- one\n"));
}

TEST_CASE("edit repairs a note that has a TODO keyword, either way") {
  TestCli cli;
  for (const std::string status : {"TODO", "DONE"}) {
    CAPTURE(status);
    put(cli, "A48K7QZ2", status + " Ship it", ":KIND:     note\n");
    CHECK(edited(cli, {"--note"}) ==
          item_text("Ship it", "", ":KIND:     note\n"));
    put(cli, "A48K7QZ2", status + " Ship it", ":KIND:     note\n");
    CHECK(edited(cli, {"--todo"}) == item_text(status + " Ship it", "", ""));
  }
}

TEST_CASE("edit shows the warnings that a change adds") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it");
  put(cli, "B7QM2D9X", "DROPPED Set up mail");
  const Output output = cli.run({"edit", "A48", "--needs", "B7Q"});
  CHECK(output.out == "A48 TODO Ship it\n");
  CHECK(output.err == "warning: needs B7QM2D9X, which is dropped (run: jr dep "
                      "A48K7QZ2 rm B7QM2D9X)\n");
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("edit --due none keeps text that was written after the date") {
  TestCli cli;
  put_text(cli, item_text("TODO Ship it",
                          "DEADLINE: <2026-12-25 Fri> ask Bob first\n", "",
                          "Text.\n"));
  CHECK(edited(cli, {"--due", "none"}) ==
        item_text("TODO Ship it", "", "", "ask Bob first\nText.\n"));
  // In front of a new description too.
  put_text(cli, item_text("TODO Ship it",
                          "DEADLINE: <2026-12-25 Fri> ask Bob first\n", "",
                          "Text.\n"));
  CHECK(edited(cli, {"--due", "none", "-d", "New"}) ==
        item_text("TODO Ship it", "", "", "ask Bob first\nNew\n"));
}

TEST_CASE("edit --proj refuses to make a path point into another project") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    ~/notes.org src/auth/\n");
  jumpring::write_file(StoreLayout(cli.store()).projects,
                       "- webapp :: " + std::string(40, 'a') +
                           "\n- infra :: " + std::string(40, 'b') + "\n");
  CHECK(refusal(cli, {"--proj", "infra"}) ==
        "error: src/auth/ is in project webapp, but would then point into "
        "infra; first change it to webapp:src/auth/ in the item's file\n");
  CHECK(refusal(cli, {"--global"}).find("src/auth/") != std::string::npos);
  edited(cli, {"--proj", "webapp", "-p", "1"});

  // With the project's name in front, it stays right.
  put(cli, "A48K7QZ2", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    webapp:src/auth/\n");
  edited(cli, {"--proj", "infra"});
  // Repairing a name that no project has.
  put(cli, "A48K7QZ2", "TODO Ship it",
      ":PROJECT:  wepapp\n:FILES:    src/auth/\n");
  edited(cli, {"--proj", "webapp"});
}
