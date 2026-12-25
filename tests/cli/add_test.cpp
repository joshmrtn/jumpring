#include "core/error.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/snapshot.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "test_cli.hpp"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using jumpring::ExitCode;
using jumpring::Id;
using jumpring::Item;
using jumpring::Kind;
using jumpring::Output;
using jumpring::Status;
using jumpring::StoreLayout;

namespace {

std::vector<Item> items_in(const std::filesystem::path& store) {
  const auto loaded = jumpring::load_items(StoreLayout(store).items);
  CHECK(loaded.findings.empty());
  const auto items = loaded.snapshot.items();
  return {items.begin(), items.end()};
}

// Runs a command that must work and leave one item, and returns that.
Item add_one(TestCli& cli, std::vector<std::string> args) {
  const Output output = cli.run(std::move(args));
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);
  const std::vector<Item> items = items_in(cli.store());
  REQUIRE(items.size() == 1);
  return items.front();
}

// Runs a command that must be refused without adding anything.
std::string refusal(TestCli& cli, std::vector<std::string> args) {
  const Output output = cli.run(std::move(args));
  CHECK(output.out.empty());
  CHECK(output.exit_code == ExitCode::invalid);
  const std::filesystem::path items = StoreLayout(cli.store()).items;
  CHECK((!std::filesystem::exists(items) || std::filesystem::is_empty(items)));
  return output.err;
}

} // namespace

TEST_CASE("add creates a TODO and prints its handle") {
  TestCli cli;
  const Output output = cli.run({"add", "Fix the login page", "--global"});
  CHECK(output.err.empty());
  CHECK(output.exit_code == ExitCode::success);

  const std::vector<Item> items = items_in(cli.store());
  REQUIRE(items.size() == 1);
  const Item& item = items.front();
  CHECK(output.out == std::string(item.id.text().substr(0, 3)) + "\n");
  CHECK(jumpring::read_file(StoreLayout(cli.store()).items /
                            (std::string(item.id.text()) + ".org")) ==
        "#+TODO: TODO | DONE DROPPED\n"
        "* TODO Fix the login page\n"
        ":PROPERTIES:\n"
        ":JR_ID:    " +
            std::string(item.id.text()) +
            "\n"
            ":CREATED:  [2026-12-20 Sun 09:12]\n"
            ":END:\n");
}

TEST_CASE("add stores the summary, priority and author") {
  TestCli cli;
  cli.invocation.env["JR_AUTHOR"] = "claude";
  const Item item = add_one(
      cli, {"add", " Title ", "-s", "What it's about", "-p", "1", "--global"});
  CHECK(item.title == "Title");
  CHECK(item.status == Status::todo);
  CHECK(item.kind == Kind::todo);
  CHECK(item.summary == "What it's about");
  CHECK(item.priority == 1);
  CHECK(item.author == "claude");
}

TEST_CASE("add --note creates a note") {
  TestCli cli;
  const Item item = add_one(cli, {"add", "A finding", "--note", "--global"});
  CHECK(item.status == Status::none);
  CHECK(item.kind == Kind::note);
}

TEST_CASE("add counts an empty JR_AUTHOR as none") {
  TestCli cli;
  cli.invocation.env["JR_AUTHOR"] = " ";
  CHECK_FALSE(add_one(cli, {"add", "Title", "--global"}).author);
}

TEST_CASE("add gives every item its own handle") {
  TestCli cli;
  // The same seed would give the same ID, if add didn't look at the others.
  const std::string first = cli.run({"add", "One", "--global"}).out;
  const std::string second = cli.run({"add", "Two", "--global"}).out;
  CHECK(first != second);
  CHECK(items_in(cli.store()).size() == 2);
}

TEST_CASE("add stays clear of the ID of a file that can't be read") {
  TestCli cli;
  const std::string first = cli.run({"add", "One", "--global"}).out;
  const Id id = items_in(cli.store()).front().id;
  jumpring::write_file(StoreLayout(cli.store()).items /
                           (std::string(id.text()) + ".org"),
                       "no heading\n");

  const Output output = cli.run({"add", "Two", "--global"});
  CHECK(output.exit_code == ExitCode::success);
  CHECK(output.out != first);
}

TEST_CASE("add refuses arguments it can't use") {
  TestCli cli;
  CHECK(refusal(cli, {"add", "--global"}) ==
        "error: add needs a title: jr add \"Fix the login page\"\n");
  CHECK(refusal(cli, {"add", "Fix", "it", "--global"}) ==
        "error: add takes one title; put quotes around it if it has spaces\n");
  CHECK(refusal(cli, {"add", " ", "--global"}) ==
        "error: the title is empty\n");
  CHECK(refusal(cli, {"add", "One\nTwo", "--global"}) ==
        "error: the title must be one line\n");
  CHECK(refusal(cli, {"add", "Title", "-s", "", "--global"}) ==
        "error: the summary is empty\n");
  CHECK(refusal(cli, {"add", "Title", "-s", "One\rTwo", "--global"}) ==
        "error: the summary must be one line\n");
  for (const char* priority : {"0", "4", "A", "11", ""}) {
    CAPTURE(priority);
    CHECK(refusal(cli, {"add", "Title", "-p", priority, "--global"}) ==
          "error: -p must be 1, 2 or 3 (1 is the highest)\n");
  }
}

TEST_CASE("add needs --global as long as there are no projects") {
  TestCli cli;
  CHECK(refusal(cli, {"add", "Title"}) ==
        "error: jr can't tell projects apart yet; add --global to make an item "
        "that belongs to none\n");
}

TEST_CASE("add refuses a title that org would read as something else") {
  TestCli cli;
  for (const char* title :
       {"TODO conventions", "[#A] x", "Parse trailing :tags:"}) {
    CAPTURE(title);
    CHECK(refusal(cli, {"add", title, "--note", "--global"})
              .find("it would read back differently") != std::string::npos);
  }
  // Fine for a TODO: only the first keyword counts.
  CHECK(add_one(cli, {"add", "TODO conventions", "--global"}).title ==
        "TODO conventions");
}

TEST_CASE("add -d stores a description, ending in one newline") {
  for (const char* text :
       {"One\n\n  Two", "One\n\n  Two\n", "\n \nOne\n\n  Two\n\n",
        "One\r\n\r\n  Two\r\n", "One\r\r\n\n  Two\r"}) {
    CAPTURE(text);
    TestCli cli;
    CHECK(add_one(cli, {"add", "Title", "-d", text, "--global"}).description ==
          "One\n\n  Two\n");
  }
}

TEST_CASE("add -d keeps the indentation of the first line") {
  TestCli cli;
  CHECK(add_one(cli, {"add", "Title", "-d", "\n  code\ntext", "--global"})
            .description == "  code\ntext\n");
}

TEST_CASE("add -d - reads the description from stdin") {
  TestCli cli;
  // Some Windows programs start piped text with a byte order mark.
  cli.invocation.read_stdin = [] {
    return std::string("\xEF\xBB\xBF* one\r\n* two\r\n");
  };
  CHECK(add_one(cli, {"add", "Title", "-d", "-", "--global"}).description ==
        " * one\n * two\n");
}

TEST_CASE("add reads stdin only for -d -") {
  TestCli cli;
  cli.invocation.read_stdin = []() -> std::string {
    throw std::runtime_error("stdin was read");
  };
  CHECK(
      add_one(cli, {"add", "Title", "-d", "- item", "--global"}).description ==
      "- item\n");
}

TEST_CASE("add doesn't hold the lock while it waits for stdin") {
  TestCli cli;
  const StoreLayout store(cli.store());
  cli.invocation.read_stdin = [&] {
    std::filesystem::create_directories(store.lock.parent_path());
    CHECK(jumpring::try_lock_file(store.lock));
    return std::string("text");
  };
  CHECK(add_one(cli, {"add", "Title", "-d", "-", "--global"}).description ==
        "text\n");
}

TEST_CASE("add -d keeps lines with stars from becoming headings") {
  TestCli cli;
  const std::string text = "* one\n  * nested\n** Comments\n*bold*\n**\n"
                           "*** [2026-12-20 Sun 09:00] me";
  const Item item = add_one(cli, {"add", "Title", "-d", text, "--global"});
  CHECK(item.description == " * one\n  * nested\n ** Comments\n*bold*\n**\n"
                            " *** [2026-12-20 Sun 09:00] me\n");
  CHECK(item.comments.empty());
}

TEST_CASE("add -d leaves other Markdown and org as it is") {
  TestCli cli;
  const std::string text = "# Heading\n```sh\n# install\nmake\n```\n"
                           "| a | b |\n#+begin_src sh\nls\n#+end_src\n"
                           ":NOTE:\ntext\n:END:\n-----\n[fn:1] foot\n: x\n";
  CHECK(add_one(cli, {"add", "Title", "-d", text, "--global"}).description ==
        text);
}

TEST_CASE("add refuses a description it can't store") {
  TestCli cli;
  for (const char* text : {"", " \r\n\n"}) {
    CAPTURE(text);
    CHECK(refusal(cli, {"add", "Title", "-d", text, "--global"}) ==
          "error: the description is empty\n");
  }
  // Org would read these as the item's log.
  for (const char* text : {"- Note taken on [2026-12-20 Sun 09:00]",
                           ":LOGBOOK:\ntext\n:END:", ":LOGBOOK:\ntext"}) {
    CAPTURE(text);
    CHECK(refusal(cli, {"add", "Title", "-d", text, "--global"})
              .starts_with("error: can't save "));
  }
}
