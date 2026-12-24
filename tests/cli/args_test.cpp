#include "cli/args.hpp"

#include "core/error.hpp"
#include "doctest/doctest.h"

#include <array>
#include <string>
#include <vector>

using jumpring::Args;
using jumpring::ExitCode;
using jumpring::FlagKind;
using jumpring::FlagSpec;
using jumpring::JrError;

namespace {

using Strings = std::vector<std::string>;

constexpr std::array specs = {
    FlagSpec{.name = "-s", .kind = FlagKind::value},
    FlagSpec{.name = "--due", .kind = FlagKind::value},
    FlagSpec{.name = "--file", .kind = FlagKind::list},
    FlagSpec{.name = "--note", .kind = FlagKind::toggle},
};

Args parse(const Strings& args) { return jumpring::parse_args(args, specs); }

// The message parse() fails with, or "" if it doesn't fail.
std::string error(const Strings& args) {
  try {
    parse(args);
  } catch (const JrError& e) {
    CHECK(e.code() == ExitCode::invalid);
    return e.what();
  }
  return "";
}

} // namespace

TEST_CASE("parse_args sorts flags and positionals, in any order") {
  const Args args = parse({"--note", "Title", "-s", "Summary", "more"});
  CHECK(args.positionals == Strings{"Title", "more"});
  CHECK(args.has("--note"));
  CHECK(args.value("-s") == "Summary");
}

TEST_CASE("a flag that wasn't given has no value") {
  const Args args = parse({});
  CHECK(args.positionals.empty());
  CHECK_FALSE(args.has("--note"));
  CHECK_FALSE(args.value("-s").has_value());
  CHECK(args.values("--file").empty());
}

TEST_CASE("a value can follow a =") {
  CHECK(parse({"--due=+3d"}).value("--due") == "+3d");
  CHECK(parse({"-s=a=b"}).value("-s") == "a=b");
}

TEST_CASE("an empty value differs from no value") {
  CHECK(parse({"-s", ""}).value("-s") == "");
  CHECK(parse({"-s="}).value("-s") == "");
}

TEST_CASE("a list flag keeps every value in order") {
  const Args args = parse({"--file", "b", "--file=a", "--file", "b"});
  CHECK(args.values("--file") == Strings{"b", "a", "b"});
}

TEST_CASE("a value may start with a dash") {
  CHECK(parse({"-s", "-"}).value("-s") == "-");
  CHECK(parse({"-s", "- [ ] a step"}).value("-s") == "- [ ] a step");
  CHECK(parse({"-s", "--"}).value("-s") == "--");
}

TEST_CASE("a flag isn't taken as another flag's value") {
  CHECK(error({"-s", "--note"}) == "-s needs a value, but --note is a flag; "
                                   "if you mean that text, write -s=--note");
  CHECK(error({"-s", "--due=+3d"}) ==
        "-s needs a value, but --due=+3d is a flag; "
        "if you mean that text, write -s=--due=+3d");
  CHECK(parse({"-s=--note"}).value("-s") == "--note");
}

TEST_CASE("a dash alone, and all after --, are positionals") {
  CHECK(parse({"-"}).positionals == Strings{"-"});
  CHECK(parse({"--", "--note", "--", "-x"}).positionals ==
        Strings{"--note", "--", "-x"});
}

TEST_CASE("parse_args refuses arguments that don't fit") {
  CHECK(error({"--fiel", "a"}) ==
        "unknown flag --fiel (known here: -s, --due, --file, --note); "
        "put -- before text that starts with a dash");
  CHECK(error({"-s"}) == "-s needs a value");
  CHECK(error({"--due", "+1d", "--due", "+2d"}) == "--due is given twice");
  CHECK(error({"--note", "--note"}) == "--note is given twice");
  CHECK(error({"--note=yes"}) == "--note takes no value");
}

TEST_CASE("a command without flags says so") {
  try {
    jumpring::parse_args(Strings{"--note"}, {});
    FAIL("no error");
  } catch (const JrError& e) {
    CHECK(std::string(e.what()) ==
          "unknown flag --note (this command has none); "
          "put -- before text that starts with a dash");
  }
}
