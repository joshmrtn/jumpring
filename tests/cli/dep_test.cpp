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

TEST_CASE("dep adds and removes a dependency") {
  TestCli cli;
  const std::string before = put(cli, "A48K7QZ2", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":SUMMARY:  For the alerts\n");
  put(cli, "C2MZZZZZ", "DONE Pick a name");

  CHECK(done_well(cli, {"dep", "A48", "needs", "B7Q"}) ==
        "A48 TODO Ship it\n"
        "  needs B7Q TODO For the alerts\n");
  CHECK(done_well(cli, {"dep", "a48k7qz2", "needs", "#c2m"}) ==
        "A48 TODO Ship it\n"
        "  needs B7Q TODO For the alerts\n"
        "  needs C2M DONE Pick a name\n");
  const std::string both = file_text(cli, "A48K7QZ2");
  CHECK(both.find(":NEEDS:    B7QM2D9X C2MZZZZZ\n") != std::string::npos);

  CHECK(done_well(cli, {"dep", "A48", "rm", "B7Q"}) ==
        "A48 TODO Ship it\n"
        "  needs C2M DONE Pick a name\n");
  CHECK(done_well(cli, {"dep", "A48", "rm", "C2M"}) == "A48 TODO Ship it\n");
  CHECK(file_text(cli, "A48K7QZ2") == before);
}

TEST_CASE("an item is ready again once its dependency is removed") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  done_well(cli, {"dep", "A48", "needs", "B7Q"});
  CHECK(cli.run({"ready"}).out.find("Ship it") == std::string::npos);
  done_well(cli, {"dep", "A48", "rm", "B7Q"});
  CHECK(cli.run({"ready"}).out.find("Ship it") != std::string::npos);
}

TEST_CASE("dep changes nothing if there's nothing to change") {
  TestCli cli;
  const std::string text =
      put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put(cli, "C2MZZZZZ", "TODO Pick a name");
  const std::string out = "A48 TODO Ship it\n  needs B7Q TODO Set up mail\n";

  const Output again = cli.run({"dep", "A48", "needs", "B7Q"});
  CHECK(again.out == out);
  CHECK(again.err == "A48 already needs B7Q\n");
  CHECK(again.exit_code == ExitCode::success);

  const Output absent = cli.run({"dep", "A48", "rm", "C2M"});
  CHECK(absent.out == out);
  CHECK(absent.err == "A48 doesn't need C2M\n");
  CHECK(absent.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A48K7QZ2") == text);
}

TEST_CASE("dep refuses a cycle, and names the dependencies in its way") {
  TestCli cli;
  const std::string a = put(cli, "A48K7QZ2", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    A48K7QZ2\n");
  put(cli, "C2MZZZZZ", "TODO Pick a name", ":NEEDS:    B7QM2D9X\n");
  CHECK(failure(cli, {"dep", "A48", "needs", "B7Q"}, ExitCode::invalid) ==
        "error: this would be a cycle: A48 -> B7Q -> A48; first run: "
        "jr dep B7Q rm A48\n");
  CHECK(failure(cli, {"dep", "A48", "needs", "C2M"}, ExitCode::invalid) ==
        "error: this would be a cycle: A48 -> C2M -> B7Q -> A48; first run "
        "one of: jr dep C2M rm B7Q, jr dep B7Q rm A48\n");
  CHECK(file_text(cli, "A48K7QZ2") == a);

  done_well(cli, {"dep", "B7Q", "rm", "A48"});
  done_well(cli, {"dep", "A48", "needs", "C2M"});
}

TEST_CASE("dep refuses what can't be a dependency") {
  TestCli cli;
  const std::string todo = put(cli, "A48K7QZ2", "TODO Ship it");
  const std::string note = put(cli, "B7QM2D9X", "Finding", ":KIND:     note\n");
  CHECK(failure(cli, {"dep", "A48", "needs", "A48"}, ExitCode::invalid) ==
        "error: can't save this:\n"
        "  needs A48K7QZ2, which is the item itself\n");
  CHECK(failure(cli, {"dep", "A48", "needs", "B7Q"}, ExitCode::invalid) ==
        "error: can't save this:\n"
        "  needs B7QM2D9X, a note, which is never done\n");
  CHECK(failure(cli, {"dep", "B7Q", "needs", "A48"}, ExitCode::invalid) ==
        "error: can't save this:\n"
        "  needs A48K7QZ2, but a note can't need anything\n");
  CHECK(failure(cli, {"dep", "A48", "needs", "D5N"}, ExitCode::not_found) ==
        "error: no item has an ID that starts with \"D5N\"\n");
  CHECK(file_text(cli, "A48K7QZ2") == todo);
  CHECK(file_text(cli, "B7QM2D9X") == note);
}

TEST_CASE("dep warns if the needed item is dropped") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it");
  put(cli, "B7QM2D9X", "DROPPED Set up mail");
  const Output output = cli.run({"dep", "A48", "needs", "B7Q"});
  CHECK(output.out == "A48 TODO Ship it\n  needs B7Q DROPPED Set up mail\n");
  CHECK(output.err == "warning: needs B7QM2D9X, which is dropped (run: jr dep "
                      "A48K7QZ2 rm B7QM2D9X)\n");
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("dep rm repairs every kind of broken dependency") {
  TestCli cli;
  // Itself, one that's missing, a note, and one in a file that's unreadable.
  // B7Q is also in a cycle with E6P.
  put(cli, "A48K7QZ2", "TODO Ship it",
      ":NEEDS:    A48K7QZ2 D5NZZZZZ C2MZZZZZ F7RZZZZZ\n");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    E6PZZZZZ\n");
  put(cli, "C2MZZZZZ", "Finding", ":KIND:     note\n:NEEDS:    B7QM2D9X\n");
  put(cli, "E6PZZZZZ", "TODO Test it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "F7RZZZZZ", "TODO Title");
  jumpring::write_file(item_file(cli, "F7RZZZZZ"), "no heading\n");

  CHECK(done_well(cli, {"dep", "A48", "rm", "A48"}) ==
        "A48 TODO Ship it\n"
        "  needs D5NZZZZZ missing\n"
        "  needs C2M note Finding\n"
        "  needs F7R unreadable\n");
  done_well(cli, {"dep", "A48", "rm", "d5n"});
  done_well(cli, {"dep", "A48", "rm", "C2M"});
  CHECK(done_well(cli, {"dep", "A48", "rm", "F7R"}) == "A48 TODO Ship it\n");
  CHECK(done_well(cli, {"dep", "C2M", "rm", "B7Q"}) == "C2M note Finding\n");
  CHECK(done_well(cli, {"dep", "B7Q", "rm", "E6P"}) ==
        "B7Q TODO Set up mail\n");
}

TEST_CASE("dep rm never takes a missing item for one that's there") {
  TestCli cli;
  const std::string text =
      put(cli, "A48K7QZ2", "TODO Ship it", ":NEEDS:    B7QZZZZZ\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  CHECK(failure(cli, {"dep", "A48", "rm", "B7Q"}, ExitCode::ambiguous_id) ==
        "error: \"B7Q\" can be any of these:\n"
        "  B7QM TODO Set up mail\n"
        "  B7QZZZZZ missing\n");
  CHECK(file_text(cli, "A48K7QZ2") == text);
  CHECK(done_well(cli, {"dep", "A48", "rm", "B7QZ"}) == "A48 TODO Ship it\n");
}

TEST_CASE("dep leaves the rest of the file as it is") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  const std::string before = "* TODO  Ship it  :tag:\r\n:PROPERTIES:\r\n"
                             ":JR_ID: A48K7QZ2\r\n  :needs: ";
  const std::string after = "\r\n:Effort: 1h\r\n:END:\r\ncaf\xC3\xA9";
  // The same ID twice, and a word that isn't one.
  jumpring::write_file(item_file(cli, "A48K7QZ2"),
                       before + "b7qm2d9x oops C2MZZZZZ B7QM2D9X" + after);
  done_well(cli, {"dep", "A48", "rm", "B7Q"});
  CHECK(file_text(cli, "A48K7QZ2") == before + "C2MZZZZZ oops" + after);
}

TEST_CASE("dep explains how to write it") {
  TestCli cli;
  put(cli, "A48K7QZ2", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{
           {"dep"},
           {"dep", "A48"},
           {"dep", "A48", "needs"},
           {"dep", "A48", "needs", ""},
           {"dep", "", "needs", "A48"},
           {"dep", "A48", "B7Q"},
           {"dep", "A48", "needs", "B7Q", "C2M"}}) {
    CAPTURE(args.size());
    CHECK(failure(cli, args, ExitCode::invalid) ==
          "error: dep takes two IDs: jr dep A48 needs B7Q, or: jr dep A48 rm "
          "B7Q (did your shell eat a #? Leave it out, or put quotes around the "
          "ID)\n");
  }
  CHECK(failure(cli, {"dep", "A48", "blocks", "B7Q"}, ExitCode::invalid) ==
        "error: dep can't do \"blocks\", only needs and rm: jr dep A48 needs "
        "B7Q, or: jr dep A48 rm B7Q\n");
}
