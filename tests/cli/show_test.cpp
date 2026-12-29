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

// The output of a `jr show` that must work, without warnings.
std::string shown(TestCli& cli, const std::string& id) {
  const Output output = cli.run({"show", id});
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

TEST_CASE("show prints the item's file, however the ID is written") {
  TestCli cli;
  const std::string text = put(cli, "A4K7QZ2M", "TODO Fix the login page");
  put(cli, "B7QM2D9X", "TODO Another");
  for (const char* id : {"A4K", "a4k", "#A4K", "A", "a4k7qz2m", "#A4K7QZ2M"}) {
    CAPTURE(id);
    CHECK(shown(cli, id) == text);
  }
}

TEST_CASE("show leaves every byte of the file as it is") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title");
  const std::string text = "#+TODO: TODO | DONE DROPPED\r\n* TODO  Title\r\n"
                           ":PROPERTIES:\r\n:JR_ID: A4K7QZ2M\r\n:END:\r\n"
                           "caf\xC3\xA9, and no newline at the end";
  jumpring::write_file(StoreLayout(cli.store()).items / "A4K7QZ2M.org", text);
  CHECK(shown(cli, "A4K") == text);
}

TEST_CASE("show lists what blocks the item and what it blocks on top") {
  TestCli cli;
  const std::string text = put(cli, "A4K7QZ2M", "TODO Fix the login page",
                               ":NEEDS:    C2MZZZZZ B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO Pick a format", ":SUMMARY:  JWT or opaque?\n");
  put(cli, "C2MZZZZZ", "TODO Set up mail");
  put(cli, "D5NZZZZZ", "TODO Ship it", ":NEEDS:    A4K7QZ2M\n");
  CHECK(shown(cli, "A4K") == "# blocked by: C2M TODO Set up mail\n"
                             "# blocked by: B7Q TODO JWT or opaque?\n"
                             "# blocks: D5N TODO Ship it\n"
                             "\n" +
                                 text);
}

TEST_CASE("show leaves out neighbors that are done or dropped") {
  TestCli cli;
  const std::string text =
      put(cli, "A4K7QZ2M", "TODO Title", ":NEEDS:    B7QM2D9X C2MZZZZZ\n");
  put(cli, "B7QM2D9X", "DONE One");
  put(cli, "C2MZZZZZ", "DROPPED Two");
  put(cli, "D5NZZZZZ", "DONE Three", ":NEEDS:    A4K7QZ2M\n");
  CHECK(shown(cli, "A4K") == text);
}

TEST_CASE("a done item blocks nothing and isn't blocked") {
  TestCli cli;
  const std::string text =
      put(cli, "A4K7QZ2M", "DONE Title", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO One");
  put(cli, "D5NZZZZZ", "TODO Two", ":NEEDS:    A4K7QZ2M\n");
  CHECK(shown(cli, "A4K") == text);
}

TEST_CASE("show says when a neighbor is missing or can't be read") {
  TestCli cli;
  const std::string text =
      put(cli, "A4K7QZ2M", "TODO Title", ":NEEDS:    B7QM2D9X C2MZZZZZ\n");
  put(cli, "C2MZZZZZ", "TODO Broken");
  jumpring::write_file(StoreLayout(cli.store()).items / "C2MZZZZZ.org",
                       "no heading\n");
  // The missing one with its full ID, since that's what to search for.
  CHECK(shown(cli, "A4K") == "# blocked by: B7QM2D9X missing\n"
                             "# blocked by: C2M unreadable\n"
                             "\n" +
                                 text);
}

TEST_CASE("show prints a damaged file too, with warnings") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title");
  put(cli, "D5NZZZZZ", "TODO Ship it", ":NEEDS:    A4K7QZ2M\n");
  jumpring::write_file(StoreLayout(cli.store()).items / "A4K7QZ2M.org",
                       "no heading\n");
  const Output output = cli.run({"show", "A4K"});
  CHECK(output.out == "# blocks: D5N TODO Ship it\n\nno heading\n");
  CHECK(output.err.starts_with("warning: "));
  CHECK(output.exit_code == ExitCode::success);

  // Another item's damage is no reason to warn.
  CHECK(cli.run({"show", "D5N"}).err.empty());
}

TEST_CASE("show fails if the file can't be opened") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title");
  const std::filesystem::path file =
      StoreLayout(cli.store()).items / "A4K7QZ2M.org";
  std::filesystem::remove(file);
  // Nothing to find under the right name, but the ID is known: as on Linux,
  // where a lower-case name is another file.
  jumpring::write_file(StoreLayout(cli.store()).items / "a4k7qz2m.org", "x\n");
  const Output output = cli.run({"show", "A4K"});
  // Windows ignores case, so there it can be shown.
  const bool opened = std::filesystem::exists(file);
  CHECK(output.exit_code == (opened ? ExitCode::success : ExitCode::failed));
  CHECK(output.err.find("the file name a4k7qz2m.org isn't an ID in upper "
                        "case") != std::string::npos);
}

TEST_CASE("show refuses an ID that isn't there") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Title");
  for (const std::string id : {"B7Q", "A4K7QZ2N", "A4K7QZ2M2", "login", "#"}) {
    CAPTURE(id);
    CHECK(failure(cli, {"show", id}, ExitCode::not_found) ==
          "error: no item has an ID that starts with \"" + id + "\"\n");
  }
}

TEST_CASE("show lists the matches of an ambiguous ID") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Fix the login page");
  put(cli, "A4KMZZZZ", "A finding", ":SUMMARY:  In short\n");
  put(cli, "A4ZZZZZZ", "DONE Other");
  CHECK(failure(cli, {"show", "#a4k"}, ExitCode::ambiguous_id) ==
        "error: \"#a4k\" can be any of these:\n"
        "  A4K7 TODO Fix the login page\n"
        "  A4KM note In short\n");
}

TEST_CASE("show needs one ID") {
  TestCli cli;
  const std::string missing =
      "error: show needs an ID: jr show A4K (did your shell eat a #? Leave it "
      "out, or put quotes around the ID)\n";
  CHECK(failure(cli, {"show"}, ExitCode::invalid) == missing);
  CHECK(failure(cli, {"show", ""}, ExitCode::invalid) == missing);
  CHECK(failure(cli, {"show", "A4K", "B7Q"}, ExitCode::invalid) ==
        "error: show takes one ID\n");
}
