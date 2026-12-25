#include "cli/open_store.hpp"

#include "core/error.hpp"
#include "doctest/doctest.h"
#include "test_cli.hpp"

#include <filesystem>

namespace fs = std::filesystem;
using jumpring::open_store;

TEST_CASE("open_store creates the store in JR_DIR") {
  const TestCli cli;
  CHECK(open_store(cli.invocation).items == cli.store() / "items");
  CHECK(fs::exists(cli.store() / "projects.org"));
}

TEST_CASE("open_store reads JR_DIR as UTF-8") {
  TestCli cli;
  cli.invocation.env["JR_DIR"] += "-\xC3\xA9";
  open_store(cli.invocation);
  CHECK(fs::exists(cli.invocation.cwd / fs::path(u8"store-\u00E9")));
}

TEST_CASE("open_store takes a relative JR_DIR from the current directory") {
  TestCli cli;
  cli.invocation.env["JR_DIR"] = "here";
  CHECK(open_store(cli.invocation).items ==
        cli.invocation.cwd / "here" / "items");
}

TEST_CASE("open_store uses .jr in the home directory without JR_DIR") {
  TestCli cli;
  SUBCASE("not set") { cli.invocation.env.erase("JR_DIR"); }
  SUBCASE("empty") { cli.invocation.env["JR_DIR"] = ""; }
  CHECK(open_store(cli.invocation).items ==
        cli.invocation.home / ".jr" / "items");
}

TEST_CASE("open_store needs JR_DIR if there is no home directory") {
  TestCli cli;
  cli.invocation.env.erase("JR_DIR");
  cli.invocation.home.clear();
  CHECK_THROWS_AS(open_store(cli.invocation), jumpring::JrError);
}
