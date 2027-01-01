#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "test_cli.hpp"

#include <filesystem>
#include <optional>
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

// Edits A4K7QZ2M, which must work without anything on stderr, and returns the
// new text of its file.
std::string edited(TestCli& cli, std::vector<std::string> flags) {
  flags.insert(flags.begin(), {"edit", "A4K"});
  const Output output = cli.run(std::move(flags));
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  return file_text(cli, "A4K7QZ2M");
}

// The message of an edit of A4K7QZ2M that must fail and leave the file alone.
std::string refusal(TestCli& cli, std::vector<std::string> flags,
                    ExitCode code = ExitCode::invalid) {
  const std::string before = file_text(cli, "A4K7QZ2M");
  flags.insert(flags.begin(), {"edit", "A4K"});
  const Output output = cli.run(std::move(flags));
  CHECK(output.out.empty());
  CHECK(output.exit_code == code);
  CHECK(file_text(cli, "A4K7QZ2M") == before);
  return output.err;
}

// The file that put() writes, with a planning line and text below the drawer.
std::string item_text(const std::string& heading, const std::string& planning,
                      const std::string& properties,
                      const std::string& body = "") {
  return "#+TODO: TODO | DONE DROPPED\n* " + heading + "\n" + planning +
         ":PROPERTIES:\n:JR_ID:    A4K7QZ2M\n" + properties + ":END:\n" + body;
}

void put_text(const TestCli& cli, const std::string& text) {
  put(cli, "A4K7QZ2M", "TODO Title"); // makes the directory
  jumpring::write_file(item_file(cli, "A4K7QZ2M"), text);
}

} // namespace

TEST_CASE("edit changes what the flags name, and prints the item") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  const Output output = cli.run({"edit", "#a4k", "-t", " Ship 1.0 ", "-s",
                                 "The first release", "-d", "Tag it.", "-p",
                                 "1", "--sched", "+1d", "--due", "2027-01-04"});
  CHECK(output.out == "A4K TODO Ship 1.0\n");
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A4K7QZ2M") ==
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
                            "  :JR_ID: A4K7QZ2M\r\n  :summary: ";
  const std::string end = "\r\n  :Effort: 1h\r\n  :END:\r\ncaf\xC3\xA9";
  put_text(cli, start + "Old" + end);
  CHECK(edited(cli, {"-s", "New"}) == start + "New" + end);
}

TEST_CASE("edit says so if there's nothing to change") {
  TestCli cli;
  const std::string text = put(cli, "A4K7QZ2M", "TODO Ship it");
  const Output output =
      cli.run({"edit", "A4K", "-t", "Ship it", "--due", "none", "--todo"});
  CHECK(output.out == "A4K TODO Ship it\n");
  CHECK(output.err == "A4K is already like that\n");
  CHECK(output.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A4K7QZ2M") == text);
}

TEST_CASE("edit refuses arguments it can't use") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  CHECK(refusal(cli, {}) ==
        "error: edit needs a flag that says what to "
        "change, such as -p 1; jr edit --help lists them\n");
  CHECK(refusal(cli, {"-s", "new", "summary"}) == "error: edit takes one ID\n");
  CHECK(refusal(cli, {"-t", " "}) == "error: the title is empty\n");
  CHECK(refusal(cli, {"-t", "none"}) ==
        "error: a title can't be cleared; to retire the item: jr drop A4K\n");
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
  CHECK(output.err.starts_with("error: edit needs an ID: jr edit A4K"));
  CHECK(output.exit_code == ExitCode::invalid);
}

TEST_CASE("edit doesn't hold the lock while it waits for stdin") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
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
        "error: can't save A4K7QZ2M: a new description would delete what's at "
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

TEST_CASE("edit with none removes what it can't read, and says so") {
  TestCli cli;
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put_text(cli, item_text("TODO Ship it",
                          "SCHEDULED: <2026-02-30 Mon> DEADLINE: <soon>\n",
                          ":NEEDS:    oops B7QM2D9X b7\n"));
  const Output due = cli.run({"edit", "A4K", "--due", "none"});
  CHECK(due.out == "A4K TODO Ship it\n");
  CHECK(due.err.starts_with(
      "removed DEADLINE <soon>, which jr couldn't read\n"
      "warning: line 3: can't read SCHEDULED <2026-02-30 Mon> ("));
  CHECK(file_text(cli, "A4K7QZ2M") ==
        item_text("TODO Ship it", "SCHEDULED: <2026-02-30 Mon>\n",
                  ":NEEDS:    oops B7QM2D9X b7\n"));
  const Output rest =
      cli.run({"edit", "A4K", "--sched", "none", "--needs", "none"});
  CHECK(rest.err == "removed SCHEDULED <2026-02-30 Mon>, which jr couldn't "
                    "read\n"
                    "removed NEEDS oops, which jr couldn't read\n"
                    "removed NEEDS b7, which jr couldn't read\n");
  CHECK(file_text(cli, "A4K7QZ2M") == item_text("TODO Ship it", "", ""));
}

TEST_CASE("edit says what a new date replaces if it can't read that") {
  TestCli cli;
  put_text(cli, item_text("TODO Ship it", "DEADLINE: 2026-12-22 ask Bob\n", "",
                          "Text.\n"));
  CHECK(cli.run({"edit", "A4K", "--due", "2027-01-04"}).err ==
        "removed DEADLINE 2026-12-22, which jr couldn't read\n");
  CHECK(file_text(cli, "A4K7QZ2M") == item_text("TODO Ship it",
                                                "DEADLINE: <2027-01-04 Mon>\n",
                                                "", "ask Bob\nText.\n"));
}

TEST_CASE("edit keeps text in the brackets of a date") {
  TestCli cli;
  const std::string text =
      item_text("TODO Ship it", "DEADLINE: <2026-12-22 ask Bob>\n", "");
  put_text(cli, text);
  CHECK(edited(cli, {"--due", "2027-01-04"}) ==
        item_text("TODO Ship it", "DEADLINE: <2027-01-04 Mon> ask Bob\n", ""));
  put_text(cli, text);
  CHECK(edited(cli, {"--due", "none"}) ==
        item_text("TODO Ship it", "", "", "ask Bob\n"));
}

TEST_CASE("edit with none keeps text after a date it can't read") {
  TestCli cli;
  put_text(cli, item_text("TODO Ship it", "DEADLINE: <soon> ask Bob first\n",
                          "", "Text.\n"));
  CHECK(cli.run({"edit", "A4K", "--due", "none"}).err ==
        "removed DEADLINE <soon>, which jr couldn't read\n");
  CHECK(file_text(cli, "A4K7QZ2M") ==
        item_text("TODO Ship it", "", "", "ask Bob first\nText.\n"));
}

TEST_CASE("edit with none keeps text after a date without brackets") {
  TestCli cli;
  // Where such a date ends isn't known, so only its first word goes.
  put_text(cli, item_text("TODO Ship it", "DEADLINE: 2026-12-22 ask Bob\n", "",
                          "Text.\n"));
  CHECK(cli.run({"edit", "A4K", "--due", "none"}).err ==
        "removed DEADLINE 2026-12-22, which jr couldn't read\n");
  CHECK(file_text(cli, "A4K7QZ2M") ==
        item_text("TODO Ship it", "", "", "ask Bob\nText.\n"));
  // Next to a good date, where it would be a new problem in the file.
  put_text(cli, item_text("TODO Ship it",
                          "SCHEDULED: <2026-12-22 Tue> DEADLINE: <2026-12-23 "
                          "ask Bob\n",
                          ""));
  CHECK(cli.run({"edit", "A4K", "--due", "none"}).err ==
        "removed DEADLINE <2026-12-23, which jr couldn't read\n");
  CHECK(file_text(cli, "A4K7QZ2M") == item_text("TODO Ship it",
                                                "SCHEDULED: <2026-12-22 Tue>\n",
                                                "", "ask Bob\n"));
}

TEST_CASE("edit with none keeps text apart from a date without brackets") {
  // At the end of the line, it would be read as part of that date.
  for (const std::string date : {"tomorrow", "<2026-12-23"}) {
    CAPTURE(date);
    TestCli cli;
    put_text(cli,
             item_text("TODO Ship it",
                       "DEADLINE: <soon> ask Bob SCHEDULED: " + date + "\n",
                       ""));
    cli.run({"edit", "A4K", "--due", "none"});
    CHECK(file_text(cli, "A4K7QZ2M") == item_text("TODO Ship it",
                                                  "SCHEDULED: " + date + "\n",
                                                  "", "ask Bob\n"));
  }
}

TEST_CASE("edit with none keeps text that would be more than text") {
  const std::string log_note =
      "- Note taken on [2026-12-21 Mon 09:00] \\\\\n  Called.\n";
  for (const std::string text :
       {"- Note taken on [2026-12-22 Tue 09:00]", ":LOGBOOK:", ":foo: bar",
        ":END:", "* one", "** Comments"}) {
    for (const std::string end : {":END:\n", ""}) {
      // Without :END:, the log note would be description.
      const std::string body = end.empty() ? "Text.\n" : log_note + "Text.\n";
      CAPTURE(text);
      CAPTURE(end);
      TestCli cli;
      const std::string heading = "* TODO Ship it\n";
      const std::string drawer = ":PROPERTIES:\n:JR_ID:    A4K7QZ2M\n" + end;
      put_text(cli,
               heading + "DEADLINE: <soon> " + text + "\n" + drawer + body);
      const Output output = cli.run({"edit", "A4K", "--due", "none"});
      CHECK(output.err == "removed DEADLINE <soon>, which jr couldn't read\n");
      CHECK(file_text(cli, "A4K7QZ2M") ==
            heading + drawer + (end.empty() ? "" : log_note) +
                "After the date: " + text + "\nText.\n");
    }
  }
}

TEST_CASE("edit with none says which other values it can't read, and stay") {
  TestCli cli;
  const std::string text =
      item_text("TODO [#D] Ship it", "", ":NEEDS+:   B7QM2D9X\n");
  put_text(cli, text);
  const Output same = cli.run({"edit", "A4K", "-p", "none", "--needs", "none"});
  CHECK(same.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A4K7QZ2M") == text);
  CHECK(same.err.starts_with("A4K is already like that\nwarning: line 2: "));
  for (const std::string value : {"[#D]", "NEEDS+ B7QM2D9X"}) {
    CAPTURE(value);
    CHECK(same.err.find(value) != std::string::npos);
  }
  // Also if something else did change.
  const Output changed =
      cli.run({"edit", "A4K", "-p", "none", "--sched", "2027-01-04"});
  CHECK(changed.err.find("[#D]") != std::string::npos);
  // Without none, that's left to jr check.
  CHECK(cli.run({"edit", "A4K", "-s", "Short"}).err.empty());
}

TEST_CASE("edit replaces a date that can't be read") {
  TestCli cli;
  put_text(cli, item_text("TODO Ship it", "DEADLINE: <soon>\n", ""));
  CHECK(cli.run({"edit", "A4K", "--due", "2027-01-04"}).err ==
        "removed DEADLINE <soon>, which jr couldn't read\n");
  CHECK(file_text(cli, "A4K7QZ2M") ==
        item_text("TODO Ship it", "DEADLINE: <2027-01-04 Mon>\n", ""));
}

TEST_CASE("edit gives a title to an item without one") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO");
  CHECK(edited(cli, {"-t", "Ship it"}) == item_text("TODO Ship it", "", ""));
}

TEST_CASE("edit --needs replaces the whole list") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QM2D9X D5NZZZZZ\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put(cli, "C2MZZZZZ", "TODO Pick a name");
  CHECK(edited(cli, {"--needs", "C2M", "--needs", "b7q", "--needs", "C2M"}) ==
        item_text("TODO Ship it", "", ":NEEDS:    C2MZZZZZ B7QM2D9X\n"));
  CHECK(refusal(cli, {"--needs", "none", "--needs", "B7Q"}) ==
        "error: --needs none means no dependencies, so it can't be used with "
        "an ID\n");
  CHECK(refusal(cli, {"--needs", "E6P"}, ExitCode::not_found) ==
        "error: no item has an ID that starts with \"E6P\"\n");
  CHECK(refusal(cli, {"--needs", "A4K"}) ==
        "error: can't save this:\n"
        "  needs A4K7QZ2M, which is the item itself\n");
}

TEST_CASE("edit --needs names the stored dependencies of a cycle") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    A4K7QZ2M\n");
  put(cli, "C2MZZZZZ", "TODO Pick a name");
  CHECK(refusal(cli, {"--needs", "C2M", "--needs", "B7Q"}) ==
        "error: this would be a cycle: A4K -> B7Q -> A4K; first run: "
        "jr dep B7Q rm A4K\n");
}

TEST_CASE("edit isn't stopped by a cycle that was there before") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    A4K7QZ2M\n");
  put(cli, "C2MZZZZZ", "TODO Pick a name");
  CHECK(edited(cli, {"--needs", "B7Q", "--needs", "C2M"}) ==
        item_text("TODO Ship it", "", ":NEEDS:    B7QM2D9X C2MZZZZZ\n"));
  CHECK(edited(cli, {"--needs", "none"}) == item_text("TODO Ship it", "", ""));
}

TEST_CASE("edit --proj replaces the projects by others that exist") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  gone\n");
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
  const std::string todo = put(cli, "A4K7QZ2M", "TODO Ship it");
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
  put(cli, "A4K7QZ2M", "DONE Ship it");
  CHECK(refusal(cli, {"--note"}) == "error: A4K is done, and a note can't be; "
                                    "first run: jr reopen A4K\n");
  put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put(cli, "C2MZZZZZ", "TODO Pick a name", ":NEEDS:    A4K7QZ2M\n");
  // One error is about another item.
  CHECK(refusal(cli, {"--note"}) ==
        "error: can't save this:\n"
        "  C2MZZZZZ: needs A4K7QZ2M, a note, which is never done\n"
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
    put(cli, "A4K7QZ2M", status + " Ship it", ":KIND:     note\n");
    CHECK(edited(cli, {"--note"}) ==
          item_text("Ship it", "", ":KIND:     note\n"));
    put(cli, "A4K7QZ2M", status + " Ship it", ":KIND:     note\n");
    CHECK(edited(cli, {"--todo"}) == item_text(status + " Ship it", "", ""));
  }
}

TEST_CASE("edit shows the warnings that a change adds") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "DROPPED Set up mail");
  const Output output = cli.run({"edit", "A4K", "--needs", "B7Q"});
  CHECK(output.out == "A4K TODO Ship it\n");
  CHECK(output.err == "warning: needs B7QM2D9X, which is dropped (run: jr dep "
                      "A4K7QZ2M rm B7QM2D9X)\n");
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
  put(cli, "A4K7QZ2M", "TODO Ship it",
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
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    webapp:src/auth/\n");
  edited(cli, {"--proj", "infra"});
  // Repairing a name that no project has.
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  wepapp\n:FILES:    src/auth/\n");
  edited(cli, {"--proj", "webapp"});
}

TEST_CASE("edit -d stores mentions as full IDs, and says what they are") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Test it");
  Output output = cli.run({"edit", "A4K", "-d", "After #b7q, not #A4K"});
  CHECK(output.err == "#b7q -> B7Q TODO Test it\n#A4K -> A4K TODO Ship it\n");
  CHECK(output.exit_code == ExitCode::success);
  const std::string text =
      item_text("TODO Ship it", "", "", "After #B7QM2D9X, not #A4K7QZ2M\n");
  CHECK(file_text(cli, "A4K7QZ2M") == text);

  output = cli.run({"edit", "A4K", "-d", "After #B7Q, not #A4K7QZ2M"});
  CHECK(output.err == "#B7Q -> B7Q TODO Test it\nA4K is already like that\n");
  CHECK(file_text(cli, "A4K7QZ2M") == text);
}

TEST_CASE("edit -d refuses mentions that aren't exactly one item") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  CHECK(refusal(cli, {"-d", "#perf"}, ExitCode::not_found) ==
        "error: can't save these mentions in the description:\n"
        "no item has an ID that starts with \"#perf\"\n"
        "If one isn't meant as a mention, mark it as code: =#perf=\n");
}

TEST_CASE("edit expands the short mentions that the item has already") {
  TestCli cli;
  put(cli, "B7QM2D9X", "TODO Test it");
  const std::string start = "See #b7q and #perf.\r\n** Comments\n";
  const std::string comment = "*** [2026-12-20 Sun 09:12]\nOr =#B7Q=, #B7Q";
  put_text(cli, item_text("TODO Ship it", "", "", start + comment));
  const Output output = cli.run({"edit", "A4K", "-p", "1"});
  CHECK(output.err == "#b7q -> B7Q TODO Test it\n");
  CHECK(output.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A4K7QZ2M") ==
        item_text("TODO [#A] Ship it", "", "",
                  "See #B7QM2D9X and #perf.\r\n** Comments\n"
                  "*** [2026-12-20 Sun 09:12]\nOr =#B7Q=, #B7QM2D9X"));
}

TEST_CASE("edit expands no mentions if there's nothing to change") {
  TestCli cli;
  const std::string text = item_text("TODO Ship it", "", "", "See #A4K.\n");
  put_text(cli, text);
  const Output output = cli.run({"edit", "A4K", "-t", "Ship it"});
  CHECK(output.err == "A4K is already like that\n");
  CHECK(file_text(cli, "A4K7QZ2M") == text);
}

TEST_CASE("edit -d expands a mention even if the text is what's stored") {
  TestCli cli;
  put(cli, "B7QM2D9X", "TODO Test it");
  put_text(cli, item_text("TODO Ship it", "", "", "See #b7q.\n"));
  const Output output = cli.run({"edit", "A4K", "-d", "See #b7q."});
  CHECK(output.err == "#b7q -> B7Q TODO Test it\n");
  CHECK(output.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A4K7QZ2M") ==
        item_text("TODO Ship it", "", "", "See #B7QM2D9X.\n"));
}

TEST_CASE("edit -d names a second heading even if a comment has a mention") {
  TestCli cli;
  put(cli, "B7QM2D9X", "TODO Test it");
  put_text(cli, item_text("TODO Ship it", "", "",
                          "* DONE Ship it\n** Comments\n"
                          "*** [2026-12-20 Sun 09:12]\nSee #b7q.\n"));
  CHECK(refusal(cli, {"-d", "new"})
            .find("a new description would delete what's at line 6") !=
        std::string::npos);
}

TEST_CASE("edit --file replaces the attached paths, and none removes them") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"src/auth/", "docs/", "none"});
  put_repo(cli, "infra", 'b', {"My Docs/"});
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    src/auth/ docs/\n");
  CHECK(edited(cli, {"--file", "docs/", "--file", "infra:My Docs/"}) ==
        item_text("TODO Ship it", "",
                  ":PROJECT:  webapp\n:FILES:    docs/ \"infra:My Docs/\"\n"));
  CHECK(refusal(cli, {"--file", "none", "--file", "src/"}) ==
        "error: --file none means no paths, so it can't be used with a path\n");
  CHECK(edited(cli, {"--file", "none"}) ==
        item_text("TODO Ship it", "", ":PROJECT:  webapp\n"));
  // A file that's really called that.
  CHECK(edited(cli, {"--file", "./none"}) ==
        item_text("TODO Ship it", "", ":PROJECT:  webapp\n:FILES:    none\n"));
}

TEST_CASE("edit --file keeps paths it can't read, and none removes them") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"docs/"});
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    /etc/hosts src/\n");
  CHECK(edited(cli, {"--file", "docs/"}) ==
        item_text("TODO Ship it", "",
                  ":PROJECT:  webapp\n:FILES:    docs/ /etc/hosts\n"));
  CHECK(cli.run({"edit", "A4K", "--file", "none"}).err ==
        "removed FILES /etc/hosts, which jr couldn't read\n");
  CHECK(file_text(cli, "A4K7QZ2M") ==
        item_text("TODO Ship it", "", ":PROJECT:  webapp\n"));
}

TEST_CASE("edit --proj with --file takes the new paths in the new project") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"src/auth/"});
  put_repo(cli, "infra", 'b', {"nvim/"});
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    src/auth/\n");
  CHECK(edited(cli, {"--proj", "infra", "--file", "webapp:src/auth/", "--file",
                     "nvim/"}) ==
        item_text("TODO Ship it", "",
                  ":PROJECT:  infra\n:FILES:    webapp:src/auth/ nvim/\n"));
  CHECK(refusal(cli, {"--global"}).find("nvim/") != std::string::npos);
  CHECK(edited(cli, {"--global", "--file", "none"}) ==
        item_text("TODO Ship it", "", ""));
}

TEST_CASE("edit --file refuses a new path that doesn't exist") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"src/"});
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  webapp\n");
  CHECK(refusal(cli, {"--file", "scr/"}).find("can't attach scr/: it isn't") !=
        std::string::npos);
  CHECK(refusal(cli, {"--file", "wepapp:src/"})
            .find("there's no project called \"wepapp\"") != std::string::npos);
}

// Else one bad path would have to go before another can be repaired.
TEST_CASE("edit --file takes what the item has already, even if it's wrong") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"src/"});
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    gone/ old:nvim/ ~/gone scr/\n");
  CHECK(edited(cli, {"--file", "gone/", "--file", "old:nvim/", "--file",
                     "~/gone", "--file", "src/"}) ==
        item_text("TODO Ship it", "",
                  ":PROJECT:  webapp\n:FILES:    gone/ old:nvim/ ~/gone "
                  "src/\n"));

  // In another project, gone/ is another path.
  put_repo(cli, "infra", 'b', {"nvim/"});
  CHECK(refusal(cli, {"--proj", "infra", "--file", "gone/"})
            .find("can't attach gone/: it isn't a directory in ") !=
        std::string::npos);
}

TEST_CASE("edit --file takes a project that only the item has") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"src/"});
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  old\n:FILES:    older:x\n");
  const Output output = cli.run(
      {"edit", "A4K", "--file", "old:a", "--file", "older:b", "--file", "c"});
  CHECK(output.exit_code == ExitCode::success);
  for (const std::string path : {"old:a", "older:b", "c"}) {
    CAPTURE(path);
    CHECK(output.err.find("can't check that " + path + " exists") !=
          std::string::npos);
  }
}

TEST_CASE("edit --file knows a path that the item has however it's written") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"src/"});
  put_repo(cli, "infra", 'b', {});
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":PROJECT:  webapp\n:FILES:    ./gone//x/ scr/\n");
  edited(cli, {"--file", "./gone//x/", "--file", "src/"});
  edited(cli, {"--proj", "infra", "--file", "webapp:gone/x/"});
  edited(cli, {"--proj", "webapp", "--file", "gone/x/"});
}

TEST_CASE("edit --file looks in the current repo even if it's new to jr") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"old.txt"});
  put(cli, "A4K7QZ2M", "TODO Ship it", ":PROJECT:  webapp\n");
  cli.invocation.cwd = cli.store().parent_path() / "worktree";
  put_files(cli.invocation.cwd, {".git/", "new.txt"});
  // Without git, it goes by the copies that jr knows.
  cli.invocation.root_commits = [](const std::filesystem::path&)
      -> std::optional<std::vector<std::string>> {
    throw jumpring::JrError("no git", ExitCode::failed);
  };
  edited(cli, {"--file", "old.txt"});
  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector{std::string(40, 'a')};
  };
  edited(cli, {"--file", "new.txt"});
}
