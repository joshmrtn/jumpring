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
  const std::string before = put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":SUMMARY:  For the alerts\n");
  put(cli, "C2MZZZZZ", "DONE Pick a name");

  CHECK(done_well(cli, {"dep", "A4K", "needs", "B7Q"}) ==
        "A4K TODO Ship it\n"
        "  needs B7Q TODO For the alerts\n");
  CHECK(done_well(cli, {"dep", "a4k7qz2m", "needs", "#c2m"}) ==
        "A4K TODO Ship it\n"
        "  needs B7Q TODO For the alerts\n"
        "  needs C2M DONE Pick a name\n");
  const std::string both = file_text(cli, "A4K7QZ2M");
  CHECK(both.find(":NEEDS:    B7QM2D9X C2MZZZZZ\n") != std::string::npos);

  CHECK(done_well(cli, {"dep", "A4K", "rm", "B7Q"}) ==
        "A4K TODO Ship it\n"
        "  needs C2M DONE Pick a name\n");
  CHECK(done_well(cli, {"dep", "A4K", "rm", "C2M"}) == "A4K TODO Ship it\n");
  CHECK(file_text(cli, "A4K7QZ2M") == before);
}

TEST_CASE("an item is ready again once its dependency is removed") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  done_well(cli, {"dep", "A4K", "needs", "B7Q"});
  CHECK(cli.run({"ready"}).out.find("Ship it") == std::string::npos);
  done_well(cli, {"dep", "A4K", "rm", "B7Q"});
  CHECK(cli.run({"ready"}).out.find("Ship it") != std::string::npos);
}

TEST_CASE("dep changes nothing if there's nothing to change") {
  TestCli cli;
  const std::string text =
      put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  put(cli, "C2MZZZZZ", "TODO Pick a name");
  const std::string out = "A4K TODO Ship it\n  needs B7Q TODO Set up mail\n";

  const Output again = cli.run({"dep", "A4K", "needs", "B7Q"});
  CHECK(again.out == out);
  CHECK(again.err == "A4K already needs B7Q\n");
  CHECK(again.exit_code == ExitCode::success);

  const Output absent = cli.run({"dep", "A4K", "rm", "C2M"});
  CHECK(absent.out == out);
  CHECK(absent.err == "A4K doesn't need C2M\n");
  CHECK(absent.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A4K7QZ2M") == text);
}

TEST_CASE("dep refuses a cycle, and names the dependencies in its way") {
  TestCli cli;
  const std::string a = put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    A4K7QZ2M\n");
  put(cli, "C2MZZZZZ", "TODO Pick a name", ":NEEDS:    B7QM2D9X\n");
  CHECK(failure(cli, {"dep", "A4K", "needs", "B7Q"}, ExitCode::invalid) ==
        "error: this would be a cycle: A4K -> B7Q -> A4K; first run: "
        "jr dep B7Q rm A4K\n");
  CHECK(failure(cli, {"dep", "A4K", "needs", "C2M"}, ExitCode::invalid) ==
        "error: this would be a cycle: A4K -> C2M -> B7Q -> A4K; first run "
        "one of: jr dep C2M rm B7Q, jr dep B7Q rm A4K\n");
  CHECK(file_text(cli, "A4K7QZ2M") == a);

  done_well(cli, {"dep", "B7Q", "rm", "A4K"});
  done_well(cli, {"dep", "A4K", "needs", "C2M"});
}

TEST_CASE("dep refuses what can't be a dependency") {
  TestCli cli;
  const std::string todo = put(cli, "A4K7QZ2M", "TODO Ship it");
  const std::string note = put(cli, "B7QM2D9X", "Finding", ":KIND:     note\n");
  CHECK(failure(cli, {"dep", "A4K", "needs", "A4K"}, ExitCode::invalid) ==
        "error: can't save this:\n"
        "  needs A4K7QZ2M, which is the item itself\n");
  CHECK(failure(cli, {"dep", "A4K", "needs", "B7Q"}, ExitCode::invalid) ==
        "error: can't save this:\n"
        "  needs B7QM2D9X, a note, which is never done\n");
  CHECK(failure(cli, {"dep", "B7Q", "needs", "A4K"}, ExitCode::invalid) ==
        "error: can't save this:\n"
        "  needs A4K7QZ2M, but a note can't need anything\n");
  CHECK(failure(cli, {"dep", "A4K", "needs", "D5N"}, ExitCode::not_found) ==
        "error: no item has an ID that starts with \"D5N\"\n");
  CHECK(file_text(cli, "A4K7QZ2M") == todo);
  CHECK(file_text(cli, "B7QM2D9X") == note);
}

TEST_CASE("dep warns if the needed item is dropped") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "DROPPED Set up mail");
  const Output output = cli.run({"dep", "A4K", "needs", "B7Q"});
  CHECK(output.out == "A4K TODO Ship it\n  needs B7Q DROPPED Set up mail\n");
  CHECK(output.err == "warning: needs B7QM2D9X, which is dropped (run: jr dep "
                      "A4K7QZ2M rm B7QM2D9X)\n");
  CHECK(output.exit_code == ExitCode::success);
}

TEST_CASE("dep rm repairs every kind of broken dependency") {
  TestCli cli;
  // Itself, one that's missing, a note, and one in a file that's unreadable.
  // B7Q is also in a cycle with E6P.
  put(cli, "A4K7QZ2M", "TODO Ship it",
      ":NEEDS:    A4K7QZ2M D5NZZZZZ C2MZZZZZ F7RZZZZZ\n");
  put(cli, "B7QM2D9X", "TODO Set up mail", ":NEEDS:    E6PZZZZZ\n");
  put(cli, "C2MZZZZZ", "Finding", ":KIND:     note\n:NEEDS:    B7QM2D9X\n");
  put(cli, "E6PZZZZZ", "TODO Test it", ":NEEDS:    B7QM2D9X\n");
  put(cli, "F7RZZZZZ", "TODO Title");
  jumpring::write_file(item_file(cli, "F7RZZZZZ"), "no heading\n");

  CHECK(done_well(cli, {"dep", "A4K", "rm", "A4K"}) ==
        "A4K TODO Ship it\n"
        "  needs D5NZZZZZ missing\n"
        "  needs C2M note Finding\n"
        "  needs F7R unreadable\n");
  done_well(cli, {"dep", "A4K", "rm", "d5n"});
  done_well(cli, {"dep", "A4K", "rm", "C2M"});
  CHECK(done_well(cli, {"dep", "A4K", "rm", "F7R"}) == "A4K TODO Ship it\n");
  CHECK(done_well(cli, {"dep", "C2M", "rm", "B7Q"}) == "C2M note Finding\n");
  CHECK(done_well(cli, {"dep", "B7Q", "rm", "E6P"}) ==
        "B7Q TODO Set up mail\n");
}

TEST_CASE("dep rm never takes a missing item for one that's there") {
  TestCli cli;
  const std::string text =
      put(cli, "A4K7QZ2M", "TODO Ship it", ":NEEDS:    B7QZZZZZ\n");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  CHECK(failure(cli, {"dep", "A4K", "rm", "B7Q"}, ExitCode::ambiguous_id) ==
        "error: \"B7Q\" can be any of these:\n"
        "  B7QM TODO Set up mail\n"
        "  B7QZZZZZ missing\n");
  CHECK(file_text(cli, "A4K7QZ2M") == text);
  CHECK(done_well(cli, {"dep", "A4K", "rm", "B7QZ"}) == "A4K TODO Ship it\n");
}

TEST_CASE("dep leaves the rest of the file as it is") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  const std::string before = "* TODO  Ship it  :tag:\r\n:PROPERTIES:\r\n"
                             ":JR_ID: A4K7QZ2M\r\n  :needs: ";
  const std::string after = "\r\n:Effort: 1h\r\n:END:\r\ncaf\xC3\xA9";
  // The same ID twice, and a word that isn't one.
  jumpring::write_file(item_file(cli, "A4K7QZ2M"),
                       before + "b7qm2d9x oops C2MZZZZZ B7QM2D9X" + after);
  done_well(cli, {"dep", "A4K", "rm", "B7Q"});
  CHECK(file_text(cli, "A4K7QZ2M") == before + "C2MZZZZZ oops" + after);
}

TEST_CASE("dep explains how to write it") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{
           {"dep"},
           {"dep", "A4K"},
           {"dep", "A4K", "needs"},
           {"dep", "A4K", "needs", ""},
           {"dep", "", "needs", "A4K"},
           {"dep", "A4K", "B7Q"},
           {"dep", "A4K", "needs", "B7Q", "C2M"}}) {
    CAPTURE(args.size());
    CHECK(failure(cli, args, ExitCode::invalid) ==
          "error: dep takes two IDs: jr dep A4K needs B7Q, or: jr dep A4K rm "
          "B7Q (did your shell eat a #? Leave it out, or put quotes around the "
          "ID)\n");
  }
  CHECK(failure(cli, {"dep", "A4K", "blocks", "B7Q"}, ExitCode::invalid) ==
        "error: dep can't do \"blocks\", only needs and rm: jr dep A4K needs "
        "B7Q, or: jr dep A4K rm B7Q\n");
}

TEST_CASE("dep expands the short mentions in the item, and says so") {
  TestCli cli;
  const std::string before = put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "TODO Set up mail");
  jumpring::write_file(item_file(cli, "A4K7QZ2M"), before + "See #b7q, #perf");

  const Output output = cli.run({"dep", "A4K", "needs", "B7Q"});
  CHECK(output.err == "#b7q -> B7Q TODO Set up mail\n");
  CHECK(output.exit_code == ExitCode::success);
  CHECK(file_text(cli, "A4K7QZ2M").ends_with(":END:\nSee #B7QM2D9X, #perf"));
}
