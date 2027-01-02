#include "cli/project_names.hpp"
#include "core/date.hpp"
#include "core/error.hpp"
#include "core/file_path.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/snapshot.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"
#include "test_cli.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using jumpring::ExitCode;
using jumpring::FilePath;
using jumpring::Id;
using jumpring::Item;
using jumpring::Kind;
using jumpring::KnownRepo;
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

// Writes projects.org by hand.
void put_projects(const TestCli& cli, const std::string& text) {
  std::filesystem::create_directories(cli.store());
  jumpring::write_file(StoreLayout(cli.store()).projects, text);
}

std::string projects_text(const TestCli& cli) {
  return jumpring::read_file(StoreLayout(cli.store()).projects);
}

// What .cache/paths says.
std::vector<KnownRepo> known_repos(const TestCli& cli) {
  return jumpring::load_path_cache(StoreLayout(cli.store()));
}

// A root commit's hash.
std::string hash(char digit) { return std::string().append(40, digit); }

// Runs the next commands in a repo with these root commits, and returns its
// directory.
std::filesystem::path
enter_repo(TestCli& cli, std::optional<std::vector<std::string>> roots) {
  const std::filesystem::path repo = cli.store().parent_path() / "repo";
  std::filesystem::create_directories(repo / ".git");
  cli.invocation.cwd = repo;
  cli.invocation.root_commits =
      [roots = std::move(roots)](const std::filesystem::path&) {
        return roots;
      };
  return repo;
}

// Adds an item to a store that has others, and returns it. `err` is what the
// command must print on stderr.
Item add_to(TestCli& cli, std::vector<std::string> args,
            const std::string& err = "") {
  std::filesystem::create_directories(StoreLayout(cli.store()).items);
  const std::vector<Item> before = items_in(cli.store());
  const Output output = cli.run(std::move(args));
  CHECK(output.err == err);
  CHECK(output.exit_code == ExitCode::success);
  for (const Item& item : items_in(cli.store())) {
    if (std::ranges::find(before, item.id, &Item::id) == before.end()) {
      return item;
    }
  }
  throw std::runtime_error("nothing was added");
}

// The message of a command that must fail without adding anything to a store
// that has other items.
std::string failure(TestCli& cli, std::vector<std::string> args,
                    ExitCode code) {
  const std::size_t before = items_in(cli.store()).size();
  const Output output = cli.run(std::move(args));
  CHECK(output.out.empty());
  CHECK(output.exit_code == code);
  CHECK(items_in(cli.store()).size() == before);
  return output.err;
}

// The line for a path that was saved, though jr can't tell if it exists.
std::string unchecked(const std::string& path, const std::string& project) {
  return "can't check that " + path +
         " exists: jr doesn't know where project " + project +
         " is on this computer; to tell it, run jr in its repo\n";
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

TEST_CASE("add makes a global item outside a repo") {
  TestCli cli;
  CHECK(add_one(cli, {"add", "Title"}).projects.empty());
  CHECK(projects_text(cli) == "#+JR_FORMAT: 1\n");
}

TEST_CASE("add registers a new repo under its folder's name") {
  TestCli cli;
  const std::filesystem::path repo = enter_repo(cli, std::vector{hash('a')});
  cli.invocation.cwd = repo / "src";
  CHECK(add_to(cli, {"add", "One"}, "registered this repo as project repo\n")
            .projects == std::vector<std::string>{"repo"});
  CHECK(projects_text(cli) == "#+JR_FORMAT: 1\n- repo :: " + hash('a') + "\n");

  // Now it's known, so nothing is registered.
  CHECK(add_to(cli, {"add", "Two"}).projects ==
        std::vector<std::string>{"repo"});
}

TEST_CASE("add finds the current repo's project by its first commits") {
  TestCli cli;
  const std::filesystem::path repo =
      enter_repo(cli, std::vector{hash('a'), hash('b')});
  // Another repo has the folder's name, which doesn't matter.
  put_projects(cli, "- repo :: " + hash('c') +
                        "\n- \"My App\" :: " + hash('b') + "\n");
  CHECK(add_to(cli, {"add", "Title"}).projects ==
        std::vector<std::string>{"My App"});

  // The same in a worktree, where .git is a file.
  std::filesystem::remove(repo / ".git");
  jumpring::write_file(repo / ".git", "gitdir: elsewhere\n");
  CHECK(add_to(cli, {"add", "Title"}).projects ==
        std::vector<std::string>{"My App"});
}

TEST_CASE("add --global doesn't run git or register the repo") {
  TestCli cli;
  enter_repo(cli, std::nullopt);
  cli.invocation.root_commits = [](const std::filesystem::path&)
      -> std::optional<std::vector<std::string>> {
    throw std::runtime_error("git was run");
  };
  CHECK(add_one(cli, {"add", "Title", "--global"}).projects.empty());
  CHECK(projects_text(cli) == "#+JR_FORMAT: 1\n");
}

TEST_CASE("add asks which project if several have the current repo") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  put_projects(cli,
               "- webapp :: " + hash('a') + "\n- fork :: " + hash('a') + "\n");
  CHECK(refusal(cli, {"add", "Title"}) ==
        "error: this repo is in projects webapp, fork; choose one with --proj "
        "NAME\n");
  CHECK(add_to(cli, {"add", "Title", "--proj", "fork"}).projects ==
        std::vector<std::string>{"fork"});
}

TEST_CASE("add doesn't take over the project of another repo") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  const std::string projects = "- repo :: " + hash('b') + "\n";
  put_projects(cli, projects);
  CHECK(refusal(cli, {"add", "Title"}) ==
        "error: jr doesn't know this repo, and there's a project called "
        "\"repo\" already, with other first commits; use --proj with a new "
        "name to add this repo, or --proj repo if the item belongs there\n");
  CHECK(projects_text(cli) == projects);
}

TEST_CASE("add doesn't name a project after a worktree or submodule") {
  TestCli cli;
  const std::filesystem::path repo = enter_repo(cli, std::vector{hash('a')});
  std::filesystem::remove(repo / ".git");
  jumpring::write_file(repo / ".git", "gitdir: elsewhere\n");
  CHECK(refusal(cli, {"add", "Title"}) ==
        "error: jr doesn't know this repo, and won't name it after a worktree "
        "or submodule; name it with --proj NAME\n");
  CHECK(projects_text(cli) == "#+JR_FORMAT: 1\n");

  add_to(cli, {"add", "Title", "--proj", "webapp"},
         "registered this repo as project webapp\n");
}

TEST_CASE("add can't recognize a repo without its first commits") {
  TestCli cli;
  const std::string end =
      "; use --proj with a project that's there, or --global\n";
  enter_repo(cli, std::vector<std::string>());
  CHECK(refusal(cli, {"add", "Title"}) ==
        "error: jr can't recognize this repo yet: it has no commits" + end);
  enter_repo(cli, std::nullopt);
  CHECK(refusal(cli, {"add", "Title"}) ==
        "error: jr can't recognize this repo yet: it's a shallow clone, "
        "without its first commits" +
            end);
  CHECK(projects_text(cli) == "#+JR_FORMAT: 1\n");
}

TEST_CASE("add asks for a name if the folder's can't be used") {
  TestCli cli;
  const std::filesystem::path parent =
      enter_repo(cli, std::vector{hash('a')}).parent_path();
  for (const std::string name : {"all", "none"}) {
    CAPTURE(name);
    std::filesystem::create_directories(parent / name / ".git");
    cli.invocation.cwd = parent / name;
    CHECK(refusal(cli, {"add", "Title"})
              .starts_with("error: jr doesn't know this repo, and can't name "
                           "it after its folder: a project can't be called \"" +
                           name + "\""));
  }
  CHECK(projects_text(cli) == "#+JR_FORMAT: 1\n");

  // At the root of a drive, which a test can't make a repo of.
  CHECK_THROWS_WITH(
      jumpring::default_projects(
          {}, jumpring::CurrentRepo{.path = "", .roots = {{hash('a')}}}),
      "jr doesn't know this repo, and its folder has no name; name it with "
      "--proj NAME");
}

TEST_CASE("add remembers where the current repo is, if it ran git") {
  TestCli cli;
  const std::filesystem::path repo = enter_repo(cli, std::vector{hash('a')});
  put_projects(cli, "- webapp :: " + hash('a') + "\n");
  add_to(cli, {"add", "Title", "--global"});
  add_to(cli, {"add", "Title", "--proj", "webapp"});
  CHECK(known_repos(cli).empty());

  add_to(cli, {"add", "Title"});
  CHECK(known_repos(cli) ==
        std::vector<KnownRepo>{{.path = repo, .roots = {hash('a')}}});
}

TEST_CASE("add keeps a repo in its project when its first commit changes") {
  TestCli cli;
  const std::filesystem::path repo = enter_repo(cli, std::vector{hash('a')});
  cli.invocation.home = repo.parent_path();
  put_projects(cli, "- webapp :: " + hash('a') + "\n");
  add_to(cli, {"add", "Title"});

  enter_repo(cli, std::vector{hash('b')});
  CHECK(add_to(cli, {"add", "Title"},
               "root changed at ~/repo; added to project webapp\n")
            .projects == std::vector<std::string>{"webapp"});
  const std::string projects =
      "- webapp :: " + hash('a') + " " + hash('b') + "\n";
  CHECK(projects_text(cli) == projects);

  // Both are known now, as when switching to an orphan branch and back.
  add_to(cli, {"add", "Title"});
  enter_repo(cli, std::vector{hash('a')});
  add_to(cli, {"add", "Title"});
  CHECK(projects_text(cli) == projects);

  // Outside the home directory, the path is shown in full.
  cli.invocation.home = repo.parent_path() / "home";
  enter_repo(cli, std::vector{hash('c')});
  const std::u8string path = repo.generic_u8string();
  add_to(cli, {"add", "Title"},
         "root changed at " + std::string(path.begin(), path.end()) +
             "; added to project webapp\n");
}

TEST_CASE("add notices a changed first commit in a worktree too") {
  TestCli cli;
  const std::filesystem::path repo = enter_repo(cli, std::vector{hash('a')});
  cli.invocation.home = repo.parent_path();
  std::filesystem::remove(repo / ".git");
  jumpring::write_file(repo / ".git", "gitdir: elsewhere\n");
  put_projects(cli, "- webapp :: " + hash('a') + "\n");
  add_to(cli, {"add", "Title"});

  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector{hash('b')};
  };
  add_to(cli, {"add", "Title"},
         "root changed at ~/repo; added to project webapp\n");
}

TEST_CASE("add recognizes a moved repo, and remembers its new place") {
  TestCli cli;
  const std::filesystem::path parent =
      enter_repo(cli, std::vector{hash('a')}).parent_path();
  cli.invocation.home = parent;
  put_projects(cli, "- webapp :: " + hash('a') + "\n");
  add_to(cli, {"add", "Title"});

  std::filesystem::rename(parent / "repo", parent / "moved");
  cli.invocation.cwd = parent / "moved";
  add_to(cli, {"add", "Title"});
  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector{hash('b')};
  };
  add_to(cli, {"add", "Title"},
         "root changed at ~/moved; added to project webapp\n");
}

TEST_CASE("add doesn't take a new repo for one that was moved away") {
  TestCli cli;
  const std::filesystem::path parent =
      enter_repo(cli, std::vector{hash('a')}).parent_path();
  put_projects(cli, "- webapp :: " + hash('a') + "\n");
  add_to(cli, {"add", "Title"});
  std::filesystem::rename(parent / "repo", parent / "moved");
  cli.invocation.cwd = parent / "moved";
  add_to(cli, {"add", "Title"});

  enter_repo(cli, std::vector{hash('b')});
  add_to(cli, {"add", "Title"}, "registered this repo as project repo\n");
}

TEST_CASE("add asks if the repo's first commit changed and several had it") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  put_projects(cli, "- webapp :: " + hash('a') + "\n");
  add_to(cli, {"add", "Title"});

  const std::string projects =
      "- webapp :: " + hash('a') + "\n- fork :: " + hash('a') + "\n";
  put_projects(cli, projects);
  enter_repo(cli, std::vector{hash('b')});
  CHECK(failure(cli, {"add", "Title"}, ExitCode::invalid) ==
        "error: this repo's root changed, and it was in projects webapp, fork; "
        "choose one with --proj NAME, and add this to its line in projects.org "
        "to keep the repo there: " +
            hash('b') + "\n");
  CHECK(projects_text(cli) == projects);
}

TEST_CASE("add registers a repo again if its project is gone") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  add_to(cli, {"add", "Title"}, "registered this repo as project repo\n");
  put_projects(cli, "");
  enter_repo(cli, std::vector{hash('b')});
  add_to(cli, {"add", "Title"}, "registered this repo as project repo\n");
  CHECK(projects_text(cli) == "- repo :: " + hash('b') + "\n");
}

TEST_CASE("add --proj NEWNAME says that this is another repo than before") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  const std::string webapp = "- webapp :: " + hash('a') + "\n";
  put_projects(cli, webapp);
  add_to(cli, {"add", "Title"});

  enter_repo(cli, std::vector{hash('b')});
  add_to(cli, {"add", "Title", "--proj", "other"},
         "registered this repo as project other\n");
  CHECK(projects_text(cli) == webapp + "- other :: " + hash('b') + "\n");

  // If the first commit changes again, it's that project's.
  enter_repo(cli, std::vector{hash('c')});
  cli.invocation.home = cli.invocation.cwd.parent_path();
  CHECK(add_to(cli, {"add", "Title"},
               "root changed at ~/repo; added to project other\n")
            .projects == std::vector<std::string>{"other"});
  CHECK(projects_text(cli) ==
        webapp + "- other :: " + hash('b') + " " + hash('c') + "\n");
}

TEST_CASE("add changes no project and remembers nothing if it's refused") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  add_to(cli, {"add", "Title"}, "registered this repo as project repo\n");
  const std::string projects = projects_text(cli);
  const std::vector<KnownRepo> known = known_repos(cli);

  enter_repo(cli, std::vector{hash('b')});
  failure(cli, {"add", "TODO conventions", "--note"}, ExitCode::invalid);
  CHECK(projects_text(cli) == projects);
  CHECK(known_repos(cli) == known);
}

TEST_CASE("add still knows a repo after a time without first commits") {
  TestCli cli;
  const std::filesystem::path repo = enter_repo(cli, std::vector{hash('a')});
  cli.invocation.home = repo.parent_path();
  add_to(cli, {"add", "Title"}, "registered this repo as project repo\n");
  // Its .git was deleted and made again, and has no commits yet.
  enter_repo(cli, std::vector<std::string>());
  failure(cli, {"add", "Title"}, ExitCode::invalid);
  enter_repo(cli, std::vector{hash('b')});
  add_to(cli, {"add", "Title"},
         "root changed at ~/repo; added to project repo\n");
}

TEST_CASE("add shows lines it can't read when a first commit changes") {
  TestCli cli;
  const std::filesystem::path repo = enter_repo(cli, std::vector{hash('a')});
  cli.invocation.home = repo.parent_path();
  // The repo can be on the second line, under another name.
  put_projects(cli, "- webapp :: " + hash('a') + "\nother\n");
  add_to(cli, {"add", "Title"});
  enter_repo(cli, std::vector{hash('b')});
  add_to(cli, {"add", "Title"},
         "root changed at ~/repo; added to project webapp\n"
         "warning: projects.org, line 2: can't read other (write it like \"- "
         "NAME :: HASH\", with quotes around a name that has spaces, or start "
         "it with # if it's a comment)\n");
}

TEST_CASE("add doesn't remember a repo that isn't in the item's project") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  add_to(cli, {"add", "Title"}, "registered this repo as project repo\n");
  const std::vector<KnownRepo> known = known_repos(cli);

  // Another jr registers another repo as "new" while this one runs git.
  cli.invocation.root_commits = [&](const std::filesystem::path&) {
    put_projects(cli, projects_text(cli) + "- new :: " + hash('c') + "\n");
    return std::vector{hash('b')};
  };
  add_to(cli, {"add", "Title", "--proj", "new"});
  CHECK(known_repos(cli) == known);
}

TEST_CASE("add --proj stores the projects, each one once, in the order given") {
  TestCli cli;
  put_projects(cli, "- webapp ::\n- infra ::\n- \"My Docs\" ::\n");
  const Item item = add_one(cli, {"add", "Title", "--proj", "My Docs",
                                  "--proj=webapp", "--proj", " My Docs "});
  CHECK(item.projects == std::vector<std::string>{"My Docs", "webapp"});
}

TEST_CASE("add --proj none is the same as --global") {
  TestCli cli;
  CHECK(add_one(cli, {"add", "Title", "--proj", "none", "--global"})
            .projects.empty());
}

TEST_CASE("add refuses a project together with none") {
  TestCli cli;
  put_projects(cli, "- webapp ::\n");
  const std::string message =
      "error: --global and --proj none mean no project, so they can't be used "
      "with --proj webapp\n";
  CHECK(refusal(cli, {"add", "Title", "--proj", "webapp", "--global"}) ==
        message);
  CHECK(refusal(cli, {"add", "Title", "--proj=none", "--proj=webapp"}) ==
        message);
}

TEST_CASE("add --proj refuses a name it doesn't know, and lists the others") {
  TestCli cli;
  CHECK(refusal(cli, {"add", "Title", "--proj", "webapp"}) ==
        "error: there's no project called \"webapp\"; projects.org has none "
        "yet\n");
  CHECK(refusal(cli, {"add", "Title", "--proj", " "}) ==
        "error: the project name is empty\n");

  put_projects(cli, "- webapp ::\n- infra ::\n");
  // One known name doesn't make up for another.
  CHECK(refusal(cli, {"add", "Title", "--proj", "infra", "--proj", "Webapp"}) ==
        "error: there's no project called \"Webapp\"; projects.org has these:\n"
        "  infra\n"
        "  webapp\n");
}

TEST_CASE("add --proj says so if projects.org has lines it can't read") {
  TestCli cli;
  // The project can be on one of them.
  put_projects(cli, "- infra ::\nwebapp\n");
  CHECK(refusal(cli, {"add", "Title", "--proj", "webapp"}) ==
        "error: there's no project called \"webapp\"; projects.org has these:\n"
        "  infra\n"
        "projects.org, line 2: can't read webapp (write it like \"- NAME :: "
        "HASH\", with quotes around a name that has spaces, or start it with # "
        "if it's a comment)\n");
  // It's no obstacle for a project that can be read.
  CHECK(add_one(cli, {"add", "Title", "--proj", "infra"}).projects ==
        std::vector<std::string>{"infra"});
}

TEST_CASE("add --proj registers the current repo under a new name") {
  TestCli cli;
  const std::filesystem::path repo = enter_repo(cli, std::vector{hash('a')});
  cli.invocation.cwd = repo / "src";
  std::filesystem::path asked;
  cli.invocation.root_commits = [&](const std::filesystem::path& path) {
    asked = path;
    return std::vector{hash('a'), hash('b')};
  };
  put_projects(cli, "- infra ::\n");

  const Item item =
      add_to(cli, {"add", "Title", "--proj", "infra", "--proj", "My App"},
             "registered this repo as project My App\n");
  CHECK(item.projects == std::vector<std::string>{"infra", "My App"});
  CHECK(asked == repo);
  CHECK(projects_text(cli) ==
        "- infra ::\n- \"My App\" :: " + hash('a') + " " + hash('b') + "\n");

  // Now it's known, so nothing is registered.
  add_to(cli, {"add", "Title", "--proj", "My App"});
}

TEST_CASE("add --proj doesn't run git for names it knows") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  cli.invocation.root_commits = [](const std::filesystem::path&)
      -> std::optional<std::vector<std::string>> {
    throw std::runtime_error("git was run");
  };
  put_projects(cli, "- infra ::\n");
  CHECK(add_one(cli, {"add", "Title", "--proj", "infra"}).projects ==
        std::vector<std::string>{"infra"});
}

TEST_CASE("add --proj doesn't register a repo twice") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a'), hash('b')});
  std::string projects = "- webapp :: " + hash('b') + "\n";
  put_projects(cli, projects);
  CHECK(refusal(cli, {"add", "Title", "--proj", "webap"}) ==
        "error: there's no project called \"webap\"; projects.org has these:\n"
        "  webapp\n"
        "This repo is in project webapp.\n");

  // A fork that was given a line of its own.
  projects += "- fork :: " + hash('b') + "\n";
  put_projects(cli, projects);
  CHECK(refusal(cli, {"add", "Title", "--proj", "webap"}) ==
        "error: there's no project called \"webap\"; projects.org has these:\n"
        "  fork\n"
        "  webapp\n"
        "This repo is in projects webapp, fork.\n");
  CHECK(projects_text(cli) == projects);
}

TEST_CASE("add --proj can't register a repo without its first commits") {
  TestCli cli;
  const std::string start =
      "error: there's no project called \"webapp\"; projects.org has none yet\n"
      "This repo can't be added as a new project yet: ";
  const std::string end = ". Use --global, or a project that's there.\n";

  enter_repo(cli, std::vector<std::string>());
  CHECK(refusal(cli, {"add", "Title", "--proj", "webapp"}) ==
        start + "it has no commits" + end);
  enter_repo(cli, std::nullopt);
  CHECK(refusal(cli, {"add", "Title", "--proj", "webapp"}) ==
        start + "it's a shallow clone, without its first commits" + end);
  CHECK(projects_text(cli) == "#+JR_FORMAT: 1\n");
}

TEST_CASE("add --proj refuses new names that can't be used") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  CHECK(refusal(cli, {"add", "Title", "--proj", "all"}) ==
        "error: a project can't be called \"all\": --proj all means every "
        "project\n");
  // NAME:path in :FILES: ends the name at the first colon.
  for (const std::string name : {"web:app", ":", "a\"b"}) {
    CAPTURE(name);
    CHECK(refusal(cli, {"add", "Title", "--proj", name}) ==
          "error: a project can't be called \"" + name +
              "\": names can't have a colon or a double quote\n");
  }
  // A repo is in one project, so one of these is a mistake.
  CHECK(refusal(cli, {"add", "Title", "--proj", "one", "--proj", "two"}) ==
        "error: there are no projects called \"one\" and \"two\", and jr can "
        "only add this repo under one name\n");
  CHECK(projects_text(cli) == "#+JR_FORMAT: 1\n");
}

TEST_CASE("add registers nothing if the item is refused") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  refusal(cli, {"add", "TODO conventions", "--note", "--proj", "webapp"});
  CHECK(projects_text(cli) == "#+JR_FORMAT: 1\n");
}

TEST_CASE("add shows lines it can't read when it registers a repo") {
  TestCli cli;
  enter_repo(cli, std::vector{hash('a')});
  // The repo can be on one of them, under another name.
  put_projects(cli, "- webapp :: abc\n");
  add_to(cli, {"add", "Title", "--proj", "new"},
         "registered this repo as project new\n"
         "warning: projects.org, line 1: can't read abc in project webapp "
         "(write the full hashes of root commits, :PRIVATE:, or a path that "
         "starts with ~/, / or a drive like C:/)\n");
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

TEST_CASE("add -d stores mentions as full IDs, and says what they are") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "B7QM2D9X", "Speed", ":SUMMARY:  What is slow\n");
  const Output output =
      cli.run({"add", "Title", "--global", "-d",
               "See #a4k, #A4K, #B7QM2D9X and =#A4K=.\nAlso #b7q."});
  CHECK(output.exit_code == ExitCode::success);
  CHECK(output.err == "#a4k -> A4K TODO Ship it\n"
                      "#b7q -> B7Q note Speed\n");
  bool stored = false;
  for (const Item& item : items_in(cli.store())) {
    stored = stored || item.description ==
                           "See #A4K7QZ2M, #A4K7QZ2M, #B7QM2D9X and =#A4K=.\n"
                           "Also #B7QM2D9X.\n";
  }
  CHECK(stored);
}

TEST_CASE("add refuses mentions that aren't exactly one item") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO Ship it");
  put(cli, "A4KZZZZZ", "TODO Test it");
  CHECK(failure(cli, {"add", "Title", "--global", "-d", "#perf, #a4k, #perf"},
                ExitCode::not_found) ==
        "error: can't save these mentions in the description:\n"
        "no item has an ID that starts with \"#perf\"\n"
        "\"#a4k\" can be any of these:\n"
        "  A4K7 TODO Ship it\n"
        "  A4KZ TODO Test it\n"
        "If one isn't meant as a mention, mark it as code: =#perf=\n");
  CHECK(failure(cli, {"add", "Title", "--global", "-d", "#a4k"},
                ExitCode::ambiguous_id)
            .ends_with("mark it as code: =#a4k=\n"));
}

TEST_CASE("add --sched and --due store active dates") {
  TestCli cli;
  const Item item = add_one(cli, {"add", "Title", "--sched", "2027-01-04",
                                  "--due=2027-02-01", "--global"});
  REQUIRE(item.scheduled);
  CHECK(item.scheduled->text() == "<2027-01-04 Mon>");
  REQUIRE(item.deadline);
  CHECK(item.deadline->text() == "<2027-02-01 Mon>");
}

TEST_CASE("add counts a relative date from today") {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"+0d", "<2026-12-20 Sun>"},   {"+3d", "<2026-12-23 Wed>"},
      {"+2w", "<2027-01-03 Sun>"},   {"+1m", "<2027-01-20 Wed>"},
      {"+1y", "<2027-12-20 Mon>"},   {"+12d", "<2027-01-01 Fri>"},
      {"+7973y", "<9999-12-20 Mon>"}};
  for (const auto& [text, expected] : cases) {
    CAPTURE(text);
    TestCli cli;
    const Item item = add_one(cli, {"add", "Title", "--due", text, "--global"});
    REQUIRE(item.deadline);
    CHECK(item.deadline->text() == expected);
    CHECK_FALSE(item.scheduled);
  }
}

TEST_CASE("add rolls a relative date over at the end of a month, as org does") {
  TestCli cli;
  cli.invocation.today = jumpring::Date::parse("2027-01-31").value();
  const Item item =
      add_one(cli, {"add", "Title", "--sched", "+1m", "--global"});
  REQUIRE(item.scheduled);
  CHECK(item.scheduled->text() == "<2027-03-03 Wed>");
}

TEST_CASE("add refuses a date it can't read") {
  TestCli cli;
  for (const std::string text :
       {"", "+", "+3", "+d", "3d", "-3d", "+-3d", "++3d", "+3h", "+3D", "+3dd",
        "+3d ", "+ 3d", "2027-02-29", "2027-1-4", "tomorrow", "none",
        "2027-01-04 +1w", "<2027-01-04>"}) {
    CAPTURE(text);
    CHECK(refusal(cli, {"add", "Title", "--due", text, "--global"}) ==
          "error: --due: \"" + text +
              "\" isn't a date; write one like 2027-01-04, or count from "
              "today: +3d, +2w, +1m, +1y\n");
  }
  CHECK(refusal(cli, {"add", "Title", "--sched", "soon", "--global"})
            .starts_with("error: --sched: \"soon\" isn't a date;"));
}

TEST_CASE("add refuses a relative date after the year 9999") {
  TestCli cli;
  for (const std::string text : {"+7974y", "+3000000d", "+4294967295w",
                                 "+4294967295y", "+99999999999999999999d"}) {
    CAPTURE(text);
    CHECK(refusal(cli, {"add", "Title", "--due", text, "--global"}) ==
          "error: --due: " + text + " is after the year 9999\n");
  }
}

TEST_CASE("add --needs stores full IDs, each one once, in the order given") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO One");
  put(cli, "B7QM2D9X", "DONE Two");
  const Item item =
      add_to(cli, {"add", "Title", "--needs", "b7q", "--needs=#A4K", "--needs",
                   "B7QM2D9X", "--global"});
  CHECK(item.needs == std::vector{Id::parse("B7QM2D9X").value(),
                                  Id::parse("A4K7QZ2M").value()});
}

TEST_CASE("add --needs refuses an ID that doesn't stand for one item") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO One");
  put(cli, "A4KMZZZZ", "TODO Two");
  CHECK(failure(cli, {"add", "Title", "--needs", "XYZ", "--global"},
                ExitCode::not_found) ==
        "error: no item has an ID that starts with \"XYZ\"\n");
  CHECK(failure(cli, {"add", "Title", "--needs", "A4K", "--global"},
                ExitCode::ambiguous_id) ==
        "error: \"A4K\" can be any of these:\n"
        "  A4K7 TODO One\n"
        "  A4KM TODO Two\n");
}

TEST_CASE("add --needs refuses what is never done") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "A finding", ":KIND:     note\n");
  put(cli, "B7QM2D9X",
      "TODO Water the plants\nSCHEDULED: <2026-12-21 Mon +1w>");
  // No fix: the dependency it would remove isn't stored.
  CHECK(
      failure(cli,
              {"add", "Title", "--needs", "A4K", "--needs", "B7Q", "--global"},
              ExitCode::invalid) ==
      "error: can't save this:\n"
      "  needs A4K7QZ2M, a note, which is never done\n"
      "  needs B7QM2D9X, which repeats, so it's never done\n");
}

TEST_CASE("add refuses a note that needs something") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO One");
  CHECK(failure(cli, {"add", "Title", "--note", "--needs", "A4K", "--global"},
                ExitCode::invalid) ==
        "error: can't save this:\n"
        "  needs A4K7QZ2M, but a note can't need anything\n");
}

TEST_CASE("add --needs warns about a dropped item, but adds the new one") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "DROPPED One");
  const Output output = cli.run({"add", "Title", "--needs", "A4K", "--global"});
  CHECK(output.exit_code == ExitCode::success);
  CHECK(output.out.size() == 4); // the handle and a newline
  const std::vector<Item> items = items_in(cli.store());
  REQUIRE(items.size() == 2);
  const Item& item = items[items[0].title == "Title" ? 0 : 1];
  CHECK(output.err ==
        "warning: needs A4K7QZ2M, which is dropped (run: jr dep " +
            std::string(item.id.text()) + " rm A4K7QZ2M)\n");
}

TEST_CASE("add neither refuses nor repeats problems that were there before") {
  TestCli cli;
  put(cli, "A4K7QZ2M", "TODO In a cycle", ":NEEDS:    B7QM2D9X\n");
  put(cli, "B7QM2D9X", "TODO In it too", ":NEEDS:    A4K7QZ2M\n");
  put(cli, "C2MZZZZZ", "TODO Needs a dropped one", ":NEEDS:    D5NZZZZZ\n");
  put(cli, "D5NZZZZZ", "DROPPED One");
  CHECK(add_to(cli, {"add", "Title", "--needs", "A4K", "--global"}).needs ==
        std::vector{Id::parse("A4K7QZ2M").value()});
}

TEST_CASE("add --file attaches paths in the repo, in a project or at home") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"src/auth/"});
  put_repo(cli, "infra", 'b', {"My Docs/"});
  put_files(cli.invocation.home, {".config/git/"});
  const Item item = add_to(cli, {"add", "Title", "--proj", "webapp", "--file",
                                 "src/auth/", "--file", "infra:My Docs/",
                                 "--file", "~/.config/git/", "--file", "~"});
  CHECK(item.files ==
        std::vector<FilePath>{
            {.path = "src/auth/"},
            {.kind = FilePath::Kind::project,
             .project = "infra",
             .path = "My Docs/"},
            {.kind = FilePath::Kind::home, .path = ".config/git/"},
            {.kind = FilePath::Kind::home, .path = ""}});
}

TEST_CASE("add --file ends a project's name at the first colon") {
  TestCli cli;
  put_projects(cli,
               "- a :: " + hash('a') + "\n- webapp :: " + hash('b') + "\n");
  // Windows has no files with a colon in their name, so the repos aren't there.
  const Item item =
      add_to(cli,
             {"add", "Title", "--global", "--file", "a:b.txt", "--file",
              "webapp:a:b.txt"},
             unchecked("a:b.txt", "a") + unchecked("webapp:a:b.txt", "webapp"));
  constexpr auto project = FilePath::Kind::project;
  CHECK(item.files ==
        std::vector<FilePath>{
            {.kind = project, .project = "a", .path = "b.txt"},
            {.kind = project, .project = "webapp", .path = "a:b.txt"}});
}

TEST_CASE("add --file stores each path once, in its shortest form") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"src/auth/", "src/..hidden"});
  put_repo(cli, "infra", 'b', {"nvim/"});
  put_files(cli.invocation.home, {".config/git/"});
  const Item item =
      add_to(cli, {"add", "Title", "--proj", "webapp", "--file", "./src//auth/",
                   "--file", "src/cli/../auth/.", "--file", "infra:./nvim/x/..",
                   "--file", "~/./.config/git", "--file", "src/..hidden"});
  CHECK(item.files == std::vector<FilePath>{
                          {.path = "src/auth/"},
                          {.kind = FilePath::Kind::project,
                           .project = "infra",
                           .path = "nvim/"},
                          {.kind = FilePath::Kind::home, .path = ".config/git"},
                          {.path = "src/..hidden"}});
}

// Shells replace an unquoted ~ before jr sees it.
TEST_CASE("add --file turns a full path in the home directory into ~/path") {
  TestCli cli;
  const std::string home = cli.invocation.home.string();
  put_files(cli.invocation.home, {".config/git/", "notes.org", "b"});
  const Item item = add_one(
      cli, {"add", "Title", "--global", "--file", home + "/.config/git/",
            "--file", home + "/notes.org", "--file", home + "/a/../b", "--file",
            home, "--file", home + "/"});
  constexpr auto kind = FilePath::Kind::home;
  CHECK(item.files ==
        std::vector<FilePath>{{.kind = kind, .path = ".config/git/"},
                              {.kind = kind, .path = "notes.org"},
                              {.kind = kind, .path = "b"},
                              {.kind = kind, .path = ""}});
}

TEST_CASE("add --file refuses other full paths") {
  TestCli cli;
  const std::string home = cli.invocation.home.string();
  const auto check = [&](const std::string& path) {
    CAPTURE(path);
    CHECK(refusal(cli, {"add", "Title", "--global", "--file", path}) ==
          "error: can't attach " + path +
              ": a full path only works on this computer; use a path from the "
              "repo's top directory, NAME:path for another project, or "
              "~/path\n");
  };
  check("/etc/hosts");
  check("C:/Windows");
  check("infra:/auth");
  check(home + "-old/notes.org"); // only starts the same
  check(home + "/../other");
  cli.invocation.home.clear();
  check(home + "/notes.org");
}

TEST_CASE("add --file refuses paths that can't be stored") {
  TestCli cli;
  put_projects(cli, "- webapp :: " + hash('a') + "\n");
  std::filesystem::create_directories(StoreLayout(cli.store()).items);
  const auto message = [&](const std::string& path) {
    return refusal(cli, {"add", "Title", "--proj", "webapp", "--file", path});
  };
  const std::string outside = ": it leads out of the repo; paths start at its "
                              "top directory, not the current one\n";
  CHECK(message("../x") == "error: can't attach ../x" + outside);
  CHECK(message("infra:a/../../x") ==
        "error: can't attach infra:a/../../x" + outside);
  CHECK(message("~/../x") ==
        "error: can't attach ~/../x: it leads out of the home directory\n");
  const std::string nothing = ": name a file or directory in the repo\n";
  CHECK(message(".") == "error: can't attach ." + nothing);
  CHECK(message("infra:") == "error: can't attach infra:" + nothing);
  CHECK(message("") == "error: the path for --file is empty\n");
  CHECK(message(":src/") == "error: can't attach :src/: the project's name is "
                            "missing before the colon\n");
  const std::string characters =
      "error: a path for --file can't have a double quote, a newline or "
      "another control character\n";
  CHECK(message("a\"b") == characters);
  CHECK(message("\"src/\"") == characters);
  CHECK(message("a\nb") == characters);
  // Without the ./ it would be read as another kind of path.
  CHECK(message("./~/x") ==
        "error: can't attach ./~/x: put the project's name in front, like "
        "NAME:~/x\n");
}

TEST_CASE("add --file refuses a project that projects.org doesn't have") {
  TestCli cli;
  put_repo(cli, "infra", 'b', {"nvim/"});
  const auto check = [&](const std::string& path, const std::string& name) {
    CAPTURE(path);
    CHECK(refusal(cli, {"add", "Title", "--global", "--file", path}) ==
          "error: there's no project called \"" + name +
              "\"; projects.org has these:\n  infra\n");
  };
  check("inrfa:nvim/", "inrfa");
  check("main.cpp::foo", "main.cpp");
#ifdef _WIN32
  check(R"(C:src\auth)", "C"); // relative to the current directory on C:
#endif
}

TEST_CASE("add --file takes a project with a slash in its name") {
  TestCli cli;
  put_repo(cli, "joshmrtn/infra", 'b', {"nvim/"});
  CHECK(add_one(cli,
                {"add", "Title", "--global", "--file", "joshmrtn/infra:nvim/"})
            .files == std::vector<FilePath>{{.kind = FilePath::Kind::project,
                                             .project = "joshmrtn/infra",
                                             .path = "nvim/"}});
}

TEST_CASE("add --file refuses a path that doesn't exist") {
  TestCli cli;
  const std::string webapp =
      put_repo(cli, "webapp", 'a', {"src/main.cpp"}).generic_string();
  const std::string infra =
      put_repo(cli, "infra", 'b', {"nvim/"}).generic_string();
  put_files(cli.invocation.home, {"notes.org"});
  const auto message = [&](const std::string& path) {
    return refusal(cli, {"add", "Title", "--proj", "webapp", "--file", path});
  };
  const std::string top =
      "; paths start at the repo's top directory, not the current one\n";
  CHECK(message("main.cpp") ==
        "error: can't attach main.cpp: it isn't in " + webapp + top);
  CHECK(message("infra:nvmi/") ==
        "error: can't attach infra:nvmi/: it isn't a directory in " + infra +
            top);
  CHECK(message("~/note.org") ==
        "error: can't attach ~/note.org: it isn't in your home directory\n");
  // The slash says that it's a directory.
  CHECK(message("src/main.cpp/") ==
        "error: can't attach src/main.cpp/: it isn't a directory in " + webapp +
            top);
  CHECK(message("~/notes.org/") == "error: can't attach ~/notes.org/: it isn't "
                                   "a directory in your home directory\n");
}

TEST_CASE("add --file looks in every copy of the repo") {
  TestCli cli;
  const std::filesystem::path first = put_repo(cli, "webapp", 'a', {"old.txt"});
  const std::filesystem::path second = cli.store().parent_path() / "clone";
  std::filesystem::create_directories(second / ".git");
  put_files(second, {"new.txt"});
  jumpring::remember_repo(StoreLayout(cli.store()),
                          {.path = second, .roots = {hash('a')}});
  const auto args = [](const std::string& path) {
    return std::vector<std::string>{"add",    "Title",  "--proj",
                                    "webapp", "--file", path};
  };
  CHECK(refusal(cli, args("no.txt")) ==
        "error: can't attach no.txt: it isn't in " + first.generic_string() +
            " or " + second.generic_string() +
            "; paths start at the repo's top directory, not the current one\n");
  add_to(cli, args("old.txt"));
  add_to(cli, args("new.txt"));
}

TEST_CASE("add --file says so if it can't tell whether a path exists") {
  TestCli cli;
  const std::filesystem::path repo = put_repo(cli, "webapp", 'a', {"src/"});
  std::filesystem::remove_all(repo); // moved, say
  add_to(cli, {"add", "Title", "--proj", "webapp", "--file", "src/"},
         unchecked("src/", "webapp"));
  cli.invocation.home.clear();
  add_to(cli, {"add", "Title", "--global", "--file", "~/notes.org"},
         "can't check that ~/notes.org exists: jr doesn't know where your home "
         "directory is\n");
}

TEST_CASE("add --file finds the paths of a repo that it registers") {
  TestCli cli;
  const std::filesystem::path repo = enter_repo(cli, {{hash('a')}});
  put_files(repo, {"src/"});
  CHECK(refusal(cli, {"add", "Title", "--file", "scr/"})
            .find("can't attach scr/: ") != std::string::npos);
  CHECK(projects_text(cli).find("repo") == std::string::npos);
  const Item item =
      add_to(cli, {"add", "Title", "--file", "src/", "--file", "repo:src/"},
             "registered this repo as project repo\n");
  CHECK(item.files.size() == 2);
}

TEST_CASE("add --file looks in the current repo even if it's new to jr") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"old.txt"});
  put_files(enter_repo(cli, {{hash('a')}}), {"new.txt"}); // a worktree, say
  add_to(cli, {"add", "Title", "--proj", "webapp", "--file", "new.txt"});
  CHECK(known_repos(cli).size() == 2);
}

TEST_CASE("add --file goes by the root commits that the repo has now") {
  TestCli cli;
  put_repo(cli, "old", 'a', {});
  const std::filesystem::path repo = enter_repo(cli, {{hash('b')}});
  put_files(repo, {"src/"});
  jumpring::remember_repo(StoreLayout(cli.store()),
                          {.path = repo, .roots = {hash('a')}});
  SUBCASE("another repo in the same place") {
    CHECK(refusal(cli, {"add", "Title", "--proj", "new", "--file", "scr/"})
              .find("can't attach scr/: ") != std::string::npos);
    add_to(cli, {"add", "Title", "--proj", "new", "--file", "src/"},
           "registered this repo as project new\n");
  }
  SUBCASE("the same repo with its history rewritten") {
    CHECK(refusal(cli, {"add", "Title", "--file", "scr/"})
              .find("can't attach scr/: ") != std::string::npos);
    const Output output = cli.run({"add", "Title", "--file", "src/"});
    CHECK(output.exit_code == ExitCode::success);
    CHECK(output.err.find("can't check") == std::string::npos);
  }
}

#ifdef _WIN32
TEST_CASE("add --file refuses a full path behind a name or ~") {
  TestCli cli;
  put_repo(cli, "infra", 'b', {});
  for (const std::string path : {"infra:C:/Windows/", "~/C:/Windows/"}) {
    CAPTURE(path);
    CHECK(refusal(cli, {"add", "Title", "--global", "--file", path})
              .find("it isn't a directory in ") != std::string::npos);
  }
}
#endif

TEST_CASE("add --file needs one project for a path without a name") {
  TestCli cli;
  const std::string err =
      refusal(cli, {"add", "Title", "--global", "--file", "src/"});
  CHECK(err.find("can't tell which project src/ is in: the item has none") !=
        std::string::npos);
}

TEST_CASE("add --file none attaches nothing") {
  TestCli cli;
  CHECK(add_one(cli, {"add", "Title", "--global", "--file", "none"})
            .files.empty());
}

TEST_CASE("add --file knows the home directory however it's spelled") {
  for (const std::string end : {"/", "//", "/x/..", "/."}) {
    CAPTURE(end);
    TestCli cli;
    const std::string plain = cli.invocation.home.string();
    // Linux only finds ~/x/.. if x is there.
    put_files(cli.invocation.home, {".config/git/", "x/"});
    cli.invocation.home += end;
    const Item item = add_one(cli, {"add", "Title", "--global", "--file",
                                    plain + "//.config/git/", "--file", plain});
    constexpr auto kind = FilePath::Kind::home;
    CHECK(item.files ==
          std::vector<FilePath>{{.kind = kind, .path = ".config/git/"},
                                {.kind = kind, .path = ""}});
  }
}

TEST_CASE("add --file doesn't take a path before a colon for a project") {
  TestCli cli;
  const auto check = [&](const std::string& path, const std::string& named) {
    CAPTURE(path);
    CHECK(refusal(cli, {"add", "Title", "--global", "--file", path}) ==
          "error: can't attach " + path +
              ": what's before the colon isn't a project's name; if the colon "
              "is part of the file's name, use NAME:" +
              named + "\n");
  };
  check("src/main.cpp:42", "src/main.cpp:42");
  check("./a:b.txt", "a:b.txt");
}

#ifdef _WIN32 // elsewhere, a backslash is part of a name
TEST_CASE("add --file stores backslashes as slashes") {
  TestCli cli;
  put_repo(cli, "webapp", 'a', {"src/cli/"});
  put_repo(cli, "infra", 'b', {"nvim/init.lua"});
  put_files(cli.invocation.home, {".config/git/", "x"});
  std::string home = cli.invocation.home.string() + R"(\.config\git\)";
  home.front() = static_cast<char>(std::tolower(home.front()));
  const Item item =
      add_to(cli, {"add", "Title", "--proj", "webapp", "--file",
                   R"(.\src\cli\)", "--file", "infra:nvim\\init.lua", "--file",
                   "~\\x", "--file", home});
  CHECK(item.files ==
        std::vector<FilePath>{
            {.path = "src/cli/"},
            {.kind = FilePath::Kind::project,
             .project = "infra",
             .path = "nvim/init.lua"},
            {.kind = FilePath::Kind::home, .path = "x"},
            {.kind = FilePath::Kind::home, .path = ".config/git/"}});
}
#endif

namespace {

// What `add` says on stderr for an item with this description, in a repo that
// has src/a.cpp, src/b.cpp, docs/ and README.md.
std::string hint_for(const std::string& description,
                     const std::vector<std::string>& flags = {}) {
  TestCli cli;
  cli.invocation.cwd = put_repo(
      cli, "webapp", 'a',
      {"src/a.cpp", "src/b.cpp", "docs/x.org", "README.md", "LICENSE"});
  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector{std::string(40, 'a')};
  };
  std::vector<std::string> args = {"add", "Title", "-d", description};
  args.insert(args.end(), flags.begin(), flags.end());
  const Output output = cli.run(args);
  CHECK(output.exit_code == ExitCode::success);
  // Without the ID, which is random.
  std::string err = output.err;
  const std::string id = output.out.substr(0, output.out.find('\n'));
  if (const std::size_t at = err.find(id); at != std::string::npos) {
    err.replace(at, id.size(), "ID");
  }
  return err;
}

} // namespace

TEST_CASE("add says how to attach a file that the text names") {
  const std::string hint =
      "names src/a.cpp; if it's about that: jr edit ID --file src/a.cpp\n";
  for (const std::string text :
       {"See src/a.cpp", "src/a.cpp: it's slow", "In =src/a.cpp=, line 3.",
        "(src/a.cpp)", "src/a.cpp:42 and src/a.cpp:42:7", "`src/a.cpp`",
        "./src/a.cpp", "Is it in src/a.cpp?", "src/a.cpp, src/gone.cpp"}) {
    CAPTURE(text);
    CHECK(hint_for(text) == hint);
  }
  CHECK(hint_for("docs/ and README.md, not src/b.cpp or src/a.cpp") ==
        "names docs/, README.md, src/b.cpp; if it's about those: jr edit ID "
        "--file docs/ --file README.md --file src/b.cpp\n");
}

TEST_CASE("add gives no hint if the text names no file in the repo") {
  for (const std::string text :
       {"Nothing here", "src/gone.cpp", "and/or, e.g. this...", "a.cpp", ".",
        "..", "../webapp/src/a.cpp", "/", "docs", "LICENSE",
        "https://example.com/src/a.cpp", "~/src/a.cpp"}) {
    CAPTURE(text);
    CHECK(hint_for(text).empty());
  }
}

TEST_CASE("the hint of add never cuts a path short") {
  // Each has a part that exists, such as src/.
  for (const std::string text :
       {"src/[id]/gone.tsx", "src/{a,b}.cpp", "src/(x)/gone", "src/*.cpp",
        "src/*", "src/**", "src/$gone", "src/a.cpp/", "src/a=b", "src/~x"}) {
    CAPTURE(text);
    CHECK(hint_for(text).empty());
  }
  for (const std::string text :
       {"(see src/a.cpp)", "[src/a.cpp].", "*src/a.cpp*", "'src/a.cpp'",
        "(=src/a.cpp=)", "**src/a.cpp**:"}) {
    CAPTURE(text);
    CHECK(hint_for(text).starts_with("names src/a.cpp; "));
  }
}

TEST_CASE("the hint of add quotes names that a shell would change") {
  TestCli cli;
  cli.invocation.cwd = put_repo(
      cli, "webapp", 'a', {"app/[id]/page.tsx", "app/$id.tsx", "app/it's.txt"});
  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector{std::string(40, 'a')};
  };
  const std::string err =
      cli.run({"add", "In app/[id]/page.tsx and app/$id.tsx"}).err;
  CHECK(err.find("names app/[id]/page.tsx, app/$id.tsx; ") !=
        std::string::npos);
  CHECK(err.ends_with(" --file 'app/[id]/page.tsx' --file 'app/$id.tsx'\n"));
  // No quotes work for this one in every shell.
  CHECK(cli.run({"add", "In app/it's.txt"}).err.empty());
}

#ifdef _WIN32
TEST_CASE("the hint of add leaves out full paths with backslashes") {
  CHECK(hint_for(R"(\Windows\win.ini)").empty());
  CHECK(hint_for(R"(\\localhost\C$\Windows\win.ini)").empty());
  CHECK(hint_for(R"(src\a.cpp)").starts_with("names src/a.cpp; "));
}
#endif

TEST_CASE("add gives no hint if the item can't or needn't be attached") {
  CHECK(hint_for("See src/a.cpp", {"--file", "src/b.cpp"}).empty());
  CHECK(hint_for("See src/a.cpp", {"--global"}).empty());
  CHECK(hint_for("See src/a.cpp", {"--proj", "webapp"}).empty());
}

TEST_CASE("the hint of add also goes by the title and the summary") {
  TestCli cli;
  cli.invocation.cwd = put_repo(cli, "webapp", 'a', {"src/a.cpp", "b.cpp"});
  cli.invocation.root_commits = [](const std::filesystem::path&) {
    return std::vector{std::string(40, 'a')};
  };
  const std::string err =
      cli.run({"add", "Split src/a.cpp", "-s", "And b.cpp too"}).err;
  CHECK(err.starts_with("names src/a.cpp, b.cpp; if it's about those: "));
}
