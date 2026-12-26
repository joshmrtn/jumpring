#include "cli/open_store.hpp"
#include "cli/project_names.hpp"
#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "store/path_cache.hpp"
#include "store/registry.hpp"
#include "test_cli.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using jumpring::CurrentProjects;
using jumpring::JrError;
using jumpring::KnownRepo;
using jumpring::StoreLayout;

namespace {

const char* const no_project =
    "this repo has no project yet; jr add registers it\n";

std::string root(char digit) { return std::string().append(40, digit); }

// Starts in a repo called webapp, and counts how often git runs.
class Reader {
public:
  Reader() {
    std::filesystem::create_directories(repo / ".git");
    cli.invocation.cwd = repo;
    cli.invocation.root_commits = [this](const std::filesystem::path& path) {
      CHECK(path == repo);
      ++git_runs;
      return roots;
    };
  }

  // With `projects` as the lines of projects.org.
  CurrentProjects read(const std::string& projects) {
    const StoreLayout store = jumpring::open_store(cli.invocation);
    jumpring::write_file(store.projects, projects);
    CurrentProjects result = jumpring::current_projects(
        cli.invocation, store, jumpring::load_registry(store));
    CHECK(jumpring::read_file(store.projects) == projects);
    return result;
  }

  std::vector<KnownRepo> cached() {
    return jumpring::load_path_cache(StoreLayout(cli.store()));
  }

  void remember(const std::vector<std::string>& known) {
    jumpring::remember_repo(jumpring::open_store(cli.invocation),
                            {.path = repo, .roots = known});
  }

  TestCli cli;
  std::filesystem::path repo = cli.invocation.cwd / "webapp";
  std::optional<std::vector<std::string>> roots = {{root('a')}};
  int git_runs = 0;
};

} // namespace

TEST_CASE("current_projects is empty outside a repo") {
  Reader reader;
  reader.cli.invocation.cwd = reader.repo.parent_path();
  const CurrentProjects current = reader.read("- webapp :: " + root('a'));
  CHECK(current.names.empty());
  CHECK(current.hint.empty());
  CHECK(reader.git_runs == 0);
}

TEST_CASE("current_projects runs git once for a repo it doesn't know") {
  Reader reader;
  const std::string projects =
      "- other :: " + root('b') + "\n- webapp :: " + root('a') + "\n";
  const CurrentProjects first = reader.read(projects);
  CHECK(first.names == std::vector<std::string>{"webapp"});
  CHECK(first.hint.empty());
  CHECK(reader.git_runs == 1);
  CHECK(reader.cached() ==
        std::vector{KnownRepo{.path = reader.repo, .roots = {root('a')}}});

  // Below the repo's directory too.
  reader.cli.invocation.cwd = reader.repo / "src";
  CHECK(reader.read(projects).names == std::vector<std::string>{"webapp"});
  CHECK(reader.git_runs == 1);
}

TEST_CASE("current_projects goes by the roots that jr remembers") {
  Reader reader;
  reader.remember({root('a')});
  reader.roots = {{root('c')}}; // changed since, but add notices that
  CHECK(reader.read("- webapp :: " + root('a')).names ==
        std::vector<std::string>{"webapp"});
  CHECK(reader.git_runs == 0);
  CHECK(reader.cached() ==
        std::vector{KnownRepo{.path = reader.repo, .roots = {root('a')}}});
}

TEST_CASE("current_projects follows a project that was renamed") {
  Reader reader;
  reader.read("- webapp :: " + root('a'));
  CHECK(reader.read("- shop :: " + root('a')).names ==
        std::vector<std::string>{"shop"});
}

TEST_CASE("current_projects gives every project that has the repo") {
  Reader reader;
  const CurrentProjects current =
      reader.read("- webapp :: " + root('a') + "\n- fork :: " + root('a'));
  CHECK(current.names == std::vector<std::string>{"webapp", "fork"});
  CHECK(current.hint.empty());
}

TEST_CASE("current_projects says so if the repo has no project") {
  Reader reader;
  const std::string projects = "- other :: " + root('b');
  const CurrentProjects first = reader.read(projects);
  CHECK(first.names.empty());
  CHECK(first.hint == no_project);

  // It's remembered all the same, so git doesn't run every time.
  CHECK(reader.read(projects).hint == no_project);
  CHECK(reader.git_runs == 1);

  // Registered since, by a sync with another computer.
  CHECK(reader.read("- webapp :: " + root('a')).names ==
        std::vector<std::string>{"webapp"});
}

TEST_CASE("current_projects can't recognize a repo without first commits") {
  Reader reader;
  std::string reason;
  SUBCASE("no commits yet") {
    reader.roots = std::vector<std::string>();
    reason = "it has no commits";
  }
  SUBCASE("a shallow clone") {
    reader.roots = std::nullopt;
    reason = "it's a shallow clone, without its first commits";
  }
  const CurrentProjects current = reader.read("- webapp :: " + root('a'));
  CHECK(current.names.empty());
  CHECK(current.hint == "jr can't recognize this repo yet: " + reason +
                            "; use --proj NAME to see a project\n");

  // Not remembered: it may have commits next time.
  CHECK(reader.cached().empty());
  reader.roots = {{root('a')}};
  CHECK(reader.read("- webapp :: " + root('a')).names ==
        std::vector<std::string>{"webapp"});
}

TEST_CASE("current_projects asks git again if there were no commits") {
  Reader reader;
  reader.remember({});
  CHECK(reader.read("- webapp :: " + root('a')).names ==
        std::vector<std::string>{"webapp"});
  CHECK(reader.git_runs == 1);
}

TEST_CASE("current_projects passes on that git failed") {
  Reader reader;
  reader.cli.invocation.root_commits = [](const std::filesystem::path&)
      -> std::optional<std::vector<std::string>> {
    throw JrError("git isn't installed", jumpring::ExitCode::failed);
  };
  CHECK_THROWS_AS(reader.read("- webapp :: " + root('a')), JrError);
  CHECK(reader.cached().empty());
}
