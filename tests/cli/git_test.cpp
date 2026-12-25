#include "cli/git.hpp"

#include "../scoped_env.hpp"
#include "../temp_dir.hpp"
#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using jumpring::root_commits;

namespace {

// A real repo. Uses only git's low-level commands, which don't depend on the
// user's own settings (hooks, signing).
class Repo {
public:
  explicit Repo(const std::filesystem::path& dir) : dir_(dir) {
    std::filesystem::create_directories(dir);
    git({"init", "--quiet"});
  }

  // Creates a commit without files, and returns its hash.
  [[nodiscard]] std::string
  commit(const std::string& message,
         const std::vector<std::string>& parents = {}) {
    // Git knows the empty tree without having it stored.
    std::vector<std::string> args = {"commit-tree",
                                     "4b825dc642cb6eb9a060e54bf8d69288fbee4904",
                                     "-m", message};
    for (const std::string& parent : parents) {
      args.insert(args.end(), {"-p", parent});
    }
    return git(args);
  }

  void set_head(const std::string& commit) {
    git({"update-ref", "HEAD", commit});
  }

  void replace(const std::string& commit, const std::string& by) {
    git({"replace", commit, by});
  }

  // Cuts the history off at `commit`, as `git clone --depth` does.
  void make_shallow(const std::string& commit) {
    jumpring::write_file(dir_ / ".git" / "shallow", commit + "\n");
  }

  // Checks HEAD out in another directory as well.
  void add_worktree(const std::filesystem::path& dir) {
    const std::u8string text = dir.generic_u8string();
    git({"worktree", "add", "--quiet", "--detach",
         std::string(text.begin(), text.end())});
  }

private:
  [[nodiscard]] std::string git_dir() const {
    const std::u8string text = (dir_ / ".git").generic_u8string();
    return {text.begin(), text.end()};
  }

  // Returns the output without its last newline.
  std::string git(std::vector<std::string> args) {
    args.insert(args.begin(), {"--git-dir=" + git_dir(), "-c", "user.name=Test",
                               "-c", "user.email=test@example.com"});
    // When a git hook runs the tests, GIT_INDEX_FILE is that of the hook's own
    // repo, and `worktree add` would overwrite it.
    jumpring::Environment env = jumpring::utf8_env();
    std::erase_if(env, [](const auto& variable) {
      return variable.first.starts_with("GIT_");
    });
    jumpring::ProcessResult result = jumpring::run_process("git", args, env);
    CAPTURE(result.output);
    REQUIRE(result.exit_code == 0);
    if (result.output.ends_with('\n')) {
      result.output.pop_back();
    }
    return result.output;
  }

  std::filesystem::path dir_;
};

} // namespace

TEST_CASE("root_commits finds the first commit") {
  const TempDir dir;
  // A space, and a letter that Windows' old encodings may not have.
  const std::filesystem::path path = dir.path() / u8"my répo";
  Repo repo(path);
  const std::string first = repo.commit("first");
  repo.set_head(repo.commit("second", {first}));
  CHECK(root_commits(path) == std::vector{first});
}

TEST_CASE("root_commits finds every root of a merged history") {
  const TempDir dir;
  Repo repo(dir.path());
  std::vector<std::string> roots = {repo.commit("a"), repo.commit("b")};
  repo.set_head(repo.commit("merge", roots));
  std::ranges::sort(roots);
  CHECK(root_commits(dir.path()) == roots);
}

TEST_CASE("root_commits is empty for a repo without commits") {
  const TempDir dir;
  Repo repo(dir.path());
  CHECK(root_commits(dir.path()) == std::vector<std::string>());
}

TEST_CASE("root_commits is null for a shallow clone") {
  const TempDir dir;
  Repo repo(dir.path());
  const std::string second = repo.commit("second", {repo.commit("first")});
  repo.set_head(second);
  repo.make_shallow(second);
  CHECK_FALSE(root_commits(dir.path()).has_value());
}

TEST_CASE("root_commits in a worktree is that of its repo") {
  const TempDir dir;
  Repo repo(dir.path() / "repo");
  const std::string first = repo.commit("first");
  const std::string second = repo.commit("second", {first});
  repo.set_head(second);
  repo.add_worktree(dir.path() / "tree");
  CHECK(root_commits(dir.path() / "tree") == std::vector{first});

  repo.make_shallow(second);
  CHECK_FALSE(root_commits(dir.path() / "tree").has_value());
}

#ifdef _WIN32
// Network paths (\\server\share) start the same way, but a test can't count
// on having one.
TEST_CASE("root_commits can read a path that starts with two backslashes") {
  const TempDir dir;
  Repo repo(dir.path());
  const std::string first = repo.commit("first");
  repo.set_head(first);
  std::filesystem::path path = dir.path();
  path = LR"(\\?\)" + path.make_preferred().native();
  CHECK(root_commits(path) == std::vector{first});
}
#endif

TEST_CASE("root_commits on a branch without commits uses the other ones") {
  const TempDir dir;
  Repo repo(dir.path());
  const std::string first = repo.commit("first");
  repo.set_head(first);
  jumpring::write_file(dir.path() / ".git" / "HEAD", "ref: refs/heads/new\n");
  CHECK(root_commits(dir.path()) == std::vector{first});
}

TEST_CASE("root_commits doesn't take a damaged branch for a new repo") {
  const TempDir dir;
  Repo repo(dir.path());
  jumpring::write_file(dir.path() / ".git" / "HEAD", "ref: refs/heads/main\n");
  repo.set_head(repo.commit("first"));
  jumpring::write_file(dir.path() / ".git" / "refs" / "heads" / "main", "");
  CHECK_THROWS_AS(root_commits(dir.path()), jumpring::JrError);
}

TEST_CASE("root_commits ignores a file called HEAD") {
  const TempDir dir;
  Repo repo(dir.path());
  const std::string first = repo.commit("first");
  repo.set_head(first);
  jumpring::write_file(dir.path() / "HEAD", "");
  const std::filesystem::path before = std::filesystem::current_path();
  std::filesystem::current_path(dir.path());
  CHECK(root_commits(dir.path()) == std::vector{first});
  std::filesystem::current_path(before);
}

TEST_CASE("root_commits ignores replaced commits, which clones don't have") {
  const TempDir dir;
  Repo repo(dir.path());
  const std::string first = repo.commit("first");
  const std::string second = repo.commit("second", {first});
  repo.set_head(second);
  repo.replace(second, repo.commit("other"));
  CHECK(root_commits(dir.path()) == std::vector{first});
}

TEST_CASE("root_commits isn't confused by a git hook's variables") {
  const TempDir dir;
  Repo repo(dir.path() / "repo");
  const std::string first = repo.commit("first");
  repo.set_head(first);
  Repo other(dir.path() / "other");
  other.set_head(other.commit("other"));

  const std::string other_git = (dir.path() / "other" / ".git").string();
  const ScopedEnv git_dir("GIT_DIR", other_git);
  const ScopedEnv common_dir("GIT_COMMON_DIR", other_git);
  const ScopedEnv objects("GIT_OBJECT_DIRECTORY", other_git + "/objects");
  CHECK(root_commits(dir.path() / "repo") == std::vector{first});
}

TEST_CASE("root_commits passes on why git can't read the repo") {
  const TempDir dir;
  try {
    root_commits(dir.path());
    FAIL("no exception");
  } catch (const jumpring::JrError& error) {
    const std::string message = error.what();
    CAPTURE(message);
    CHECK(message.find("not a git repository") != std::string::npos);
    CHECK(error.code() == jumpring::ExitCode::failed);
  }
}

// Someone else's repo can have settings that make git run a program.
TEST_CASE("root_commits leaves it to git to refuse someone else's repo") {
  const TempDir dir;
  Repo repo(dir.path());
  repo.set_head(repo.commit("first"));
  const ScopedEnv other_owner("GIT_TEST_ASSUME_DIFFERENT_OWNER", "1");
  CHECK_THROWS_AS(root_commits(dir.path()), jumpring::JrError);
}

TEST_CASE("root_commits doesn't use a repo further up") {
  const TempDir dir;
  Repo outer(dir.path());
  outer.set_head(outer.commit("outer"));
  std::filesystem::create_directories(dir.path() / "inner" / ".git");
  CHECK_THROWS_AS(root_commits(dir.path() / "inner"), jumpring::JrError);

  // A crash can leave an empty HEAD behind.
  Repo damaged(dir.path() / "damaged");
  damaged.set_head(damaged.commit("first"));
  jumpring::write_file(dir.path() / "damaged" / ".git" / "HEAD", "");
  CHECK_THROWS_AS(root_commits(dir.path() / "damaged"), jumpring::JrError);
}
