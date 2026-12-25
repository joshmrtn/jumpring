#include "cli/git.hpp"

#include "core/error.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace jumpring {

namespace {

// For git's command line. On Windows with forward slashes, since MSYS2's git
// takes \\ for a single backslash. Not generic_u8string(), which makes
// /server/share of the network path \\server\share.
std::string utf8(const std::filesystem::path& path) {
  std::u8string text = path.u8string();
  if constexpr (std::filesystem::path::preferred_separator == '\\') {
    std::ranges::replace(text, u8'\\', u8'/');
  }
  return {text.begin(), text.end()};
}

// What git gets to see of the environment.
Environment git_env() {
  Environment env = utf8_env();
  // When a git hook runs jr, these can be about the hook's own repo. From
  // `git rev-parse --local-env-vars`.
  for (const char* const name :
       {"GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_COMMON_DIR", "GIT_CONFIG",
        "GIT_CONFIG_COUNT", "GIT_CONFIG_PARAMETERS", "GIT_DIR",
        "GIT_GRAFT_FILE", "GIT_IMPLICIT_WORK_TREE", "GIT_INDEX_FILE",
        "GIT_NO_REPLACE_OBJECTS", "GIT_OBJECT_DIRECTORY", "GIT_PREFIX",
        "GIT_REPLACE_REF_BASE", "GIT_SHALLOW_FILE", "GIT_WORK_TREE"}) {
    env.erase(name);
  }
  // Never contact a remote, not even for a commit that a partial clone lacks.
  env["GIT_NO_LAZY_FETCH"] = "1";
  return env;
}

ProcessResult run_git(const std::filesystem::path& repo,
                      std::vector<std::string> args) {
  // Not --git-dir: with that, git skips its check that the repo is the user's
  // own. Settings in someone else's repo can make git run a program.
  //
  // Replaced commits (git replace) only exist in this clone.
  args.insert(args.begin(), {"-C", utf8(repo), "--no-replace-objects"});
  try {
    return run_process("git", args, git_env());
  } catch (const std::system_error& error) {
    if (error.code() == std::errc::no_such_file_or_directory) {
      throw JrError("can't find git, which jr needs to recognize the repo " +
                        utf8(repo) + "; is it installed and on your PATH?",
                    ExitCode::failed);
    }
    throw;
  }
}

[[noreturn]] void cant_read(const std::filesystem::path& repo,
                            std::string_view why) {
  why = why.substr(0, why.find_last_not_of("\r\n") + 1);
  throw JrError("git can't read the repo " + utf8(repo) + ": " +
                    std::string(why),
                ExitCode::failed);
}

// Whether `repo` is a shallow clone. Throws JrError unless git takes `repo`
// itself for a repo: if the .git there is damaged, git goes on to a repo
// further up, without a word.
bool is_shallow(const std::filesystem::path& repo) {
  // Prints two lines: where in the repo this is, which is empty at the top, and
  // true or false.
  const ProcessResult result =
      run_git(repo, {"rev-parse", "--show-prefix", "--is-shallow-repository"});
  if (result.exit_code != 0) {
    cant_read(repo, result.output);
  }
  // There can be warnings above them.
  const std::string output = "\n" + result.output;
  const bool shallow = output.ends_with("\n\ntrue\n");
  if (!shallow && !output.ends_with("\n\nfalse\n")) {
    cant_read(repo, "its .git is damaged");
  }
  return shallow;
}

// SHA-1, or SHA-256 in newer repos.
bool is_hash(std::string_view text) {
  return (text.size() == 40 || text.size() == 64) &&
         text.find_first_not_of("0123456789abcdef") == text.npos;
}

} // namespace

std::optional<std::vector<std::string>>
root_commits(const std::filesystem::path& repo) {
  if (is_shallow(repo)) {
    return std::nullopt;
  }
  // The -- says that HEAD isn't a file.
  ProcessResult result =
      run_git(repo, {"rev-list", "--max-parents=0", "HEAD", "--"});
  if (result.exit_code != 0) {
    // Maybe the current branch has no commits yet. Then the other branches say
    // which repo this is. In a new repo there are none, and git prints nothing.
    result = run_git(repo, {"rev-list", "--max-parents=0", "--branches",
                            "--remotes", "--tags", "--"});
  }
  if (result.exit_code != 0) {
    cant_read(repo, result.output);
  }

  std::vector<std::string> roots;
  std::string_view rest = result.output;
  while (!rest.empty()) {
    const std::size_t end = std::min(rest.find('\n'), rest.size());
    // Anything else is a warning from git.
    if (const std::string_view line = rest.substr(0, end); is_hash(line)) {
      roots.emplace_back(line);
    }
    rest.remove_prefix(std::min(end + 1, rest.size()));
  }
  std::ranges::sort(roots);
  return roots;
}

} // namespace jumpring
