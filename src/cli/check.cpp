#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/item_lines.hpp"
#include "cli/open_store.hpp"
#include "cli/project_names.hpp"
#include "cli/run.hpp"
#include "core/error.hpp"
#include "core/finding.hpp"
#include "core/id.hpp"
#include "core/mentions.hpp"
#include "core/prefix_table.hpp"
#include "core/registry.hpp"
#include "core/snapshot.hpp"
#include "core/validate.hpp"
#include "platform/platform.hpp"
#include "store/items.hpp"
#include "store/layout.hpp"
#include "store/registry.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

std::string_view severity_name(Severity severity) {
  switch (severity) {
  case Severity::error:
    return "error";
  case Severity::warning:
    return "warning";
  case Severity::note:
    return "cosmetic note"; // a note is also a kind of item
  }
  return "";
}

// "1 error", "2 errors"
std::string count_text(std::size_t count, std::string_view noun) {
  return std::to_string(count) + " " + std::string(noun) +
         (count == 1 ? "" : "s");
}

// Whether both print the same. All dependencies on a cycle have a finding of
// their own, but the user can only fix the cycle.
bool looks_same(const Finding& a, const Finding& b) {
  return a.item == b.item && a.message == b.message && a.fix == b.fix;
}

struct Problems {
  std::vector<Finding> findings;
  std::string hint = {}; // about the current repo, for stderr
};

// Whether to look for problems of the current repo too, which runs git.
enum class RepoCheck { run, skip };

// What's wrong in projects.org, and where it doesn't match the items or the
// current repo.
Problems find_project_problems(const Invocation& invocation,
                               const LoadedItems& loaded,
                               const StoreLayout& store, RepoCheck repo_check) {
  ParsedRegistry registry;
  try {
    registry = load_registry(store);
  } catch (const std::system_error& error) {
    // The problems of the items must still be shown.
    return {.findings = {
                {.severity = Severity::error,
                 .key = "cant-read-projects",
                 .message = error.what(),
                 .fix = "check projects.org's permissions, and that no other "
                        "program has it locked"}}};
  }
  std::vector<Finding> findings = unknown_projects(loaded.snapshot, registry);
  // A project's name can be in a part of a file that can't be read.
  if (loaded.findings.empty()) {
    std::ranges::move(unused_projects(loaded.snapshot, registry.projects),
                      std::back_inserter(findings));
  }
  findings.insert(findings.begin(), registry.findings.begin(),
                  registry.findings.end());
  if (repo_check == RepoCheck::skip) {
    return {.findings = std::move(findings)};
  }
  RepoProblems repo = find_repo_problems(invocation, store, registry);
  if (repo.changed_root) {
    findings.push_back(std::move(*repo.changed_root));
  }
  return {.findings = std::move(findings), .hint = std::move(repo.hint)};
}

// Everything that's wrong in the store, each problem once: errors first, and
// then in order of item ID. Those that aren't about one item come last.
Problems find_problems(const Invocation& invocation, LoadedItems loaded,
                       const StoreLayout& store, RepoCheck repo_check) {
  // After the items were loaded: jr add saves a new project before its first
  // item, so projects.org has the projects of all of them by now.
  Problems project_problems =
      find_project_problems(invocation, loaded, store, repo_check);
  std::vector<Finding> findings = std::move(loaded.findings);
  std::ranges::move(validate(loaded.snapshot), std::back_inserter(findings));
  std::ranges::move(loaded.notes, std::back_inserter(findings));
  std::ranges::move(project_problems.findings, std::back_inserter(findings));
  // Stable, so that one item's problems stay in the order of its lines, and the
  // ones that look the same stay together.
  std::ranges::stable_sort(findings, {}, [](const Finding& finding) {
    return std::tuple(finding.severity, !finding.item, finding.item);
  });
  const auto repeated = std::ranges::unique(findings, looks_same);
  findings.erase(repeated.begin(), repeated.end());
  return {.findings = std::move(findings),
          .hint = std::move(project_problems.hint)};
}

std::string finding_lines(const Finding& finding) {
  std::string lines(severity_name(finding.severity));
  if (finding.item) {
    lines += ": " + std::string(finding.item->text());
  }
  return lines + ": " + finding.message + "\n    " + finding.fix + "\n";
}

// "2 errors, 1 warning; projects.org and items/ are in /home/me/.jr"
std::string totals_line(const std::vector<Finding>& findings,
                        const StoreLayout& store) {
  std::string line;
  for (const Severity severity :
       std::array{Severity::error, Severity::warning, Severity::note}) {
    const auto count = static_cast<std::size_t>(
        std::ranges::count(findings, severity, &Finding::severity));
    if (count > 0) {
      line += (line.empty() ? "" : ", ") +
              count_text(count, severity_name(severity));
    }
  }
  // Some problems can only be fixed by hand.
  const std::u8string dir = store.projects.parent_path().u8string();
  return line + "; projects.org and items/ are in " +
         std::string(dir.begin(), dir.end()) + "\n";
}

struct NamedText {
  std::string name; // empty for stdin
  std::string text;
};

// The text that check --leaks scans: a file, or stdin for "-" or no argument.
NamedText read_scanned_text(const Invocation& invocation, const Args& args) {
  if (args.positionals.size() > 1) {
    throw JrError("check --leaks takes one file", ExitCode::invalid);
  }
  if (args.positionals.empty() && invocation.stdin_is_terminal) {
    throw JrError("check --leaks needs a file, or text piped into it",
                  ExitCode::invalid);
  }
  if (args.positionals.empty() || args.positionals.front() == "-") {
    return {.name = "", .text = invocation.read_stdin()};
  }
  const std::string& name = args.positionals.front();
  // As char8_t, because Windows takes plain char for its old encoding.
  const std::u8string utf8(name.begin(), name.end());
  try {
    std::string text = read_file(invocation.cwd / std::filesystem::path(utf8));
    return {.name = name, .text = std::move(text)};
  } catch (const std::system_error& error) {
    throw JrError("can't read " + name + ": " + error.code().message(),
                  ExitCode::failed);
  }
}

// Finds the items that a text for others gives away.
Output check_leaks(const Invocation& invocation, const Args& args) {
  const auto [name, text] = read_scanned_text(invocation, args);
  const StoreLayout store = open_store(invocation);
  const Snapshot snapshot = load_metadata(store, invocation.now).snapshot;
  const PrefixTable ids = snapshot.prefix_table();
  const std::vector<Leak> leaks = find_leaks(text, ids);
  if (leaks.empty()) {
    return {.out = "no leaks\n"};
  }

  Output output = {.exit_code = ExitCode::invalid};
  std::size_t line = 1;
  std::size_t counted = 0; // how much of `text` is in `line`
  for (const Leak& leak : leaks) {
    line += static_cast<std::size_t>(std::ranges::count(
        text.substr(counted, leak.position - counted), '\n'));
    counted = leak.position;
    // Editors and terminals can open file:line.
    const std::string place =
        (name.empty() ? "line " : name + ":") + std::to_string(line);
    for (const Id& id : leak.items) {
      output.out += place + ": " + std::string(leak.text) + " -> " +
                    item_line(snapshot, ids, id) + "\n";
    }
  }
  output.out += count_text(leaks.size(), "leak") +
                ": only you can look up these items, so write what they say "
                "instead\n";
  return output;
}

Output check(Context& context, const Args& args) {
  if (args.has("--leaks")) {
    return check_leaks(context.invocation, args);
  }
  if (!args.positionals.empty()) {
    throw JrError("check takes no arguments: it always looks at the whole "
                  "store; for one item, use jr show",
                  ExitCode::invalid);
  }
  const StoreLayout store = open_store(context.invocation);
  // Not load_metadata(): the index can miss a change to a file.
  LoadedItems loaded = load_items(store.items);
  const std::size_t items = loaded.snapshot.items().size();
  const auto [findings, hint] = find_problems(
      context.invocation, std::move(loaded), store, RepoCheck::run);
  Output output = {.err = hint};
  if (findings.empty()) {
    output.out = "no problems in " + count_text(items, "item") + "\n";
    return output;
  }

  for (const Finding& finding : findings) {
    output.out += finding_lines(finding);
  }
  output.out += totals_line(findings, store);
  if (findings.front().severity == Severity::error) {
    output.exit_code = ExitCode::invalid;
  }
  return output;
}

constexpr std::array check_flags = {
    FlagSpec{.name = "--leaks", .kind = FlagKind::toggle},
};

constexpr std::string_view check_usage =
    R"(jr check [--leaks [FILE | -]]
    Report what's wrong in the store, and how to fix it. With --leaks, find
    item IDs in a file or stdin instead, before others read it.
)";

constexpr std::string_view check_details =
    R"(Reads every item file, in all projects, and projects.org, and changes none of
them. Finds what a git merge or an edit by hand can leave behind: a date that
can't be read, an item that needs a missing one, items that wait for each other
in a circle, or a project that projects.org doesn't have.

Inside a repo, it also runs git to see if the repo's root commit has changed, as
it does when the history is rewritten: jr wouldn't find its project any more.

Errors come first, then warnings. Below each problem is the fix: a jr command,
or what to change in the file. The last line says where the files are.

Cosmetic notes come last. They're about lines that jr reads fine, but would have
written differently, such as tags that Emacs lined up on the right. There's one
for the first such line in a file. A project without items gets one too: maybe
it was added by mistake. Nothing goes wrong if you leave them.

Exits with 1 if there are errors, and with 0 if not.

    --leaks    Look for item IDs in a text instead: code, or a commit message.
               Your items are private, so an ID means nothing to others.

--leaks finds every full ID, and every # with a shorter one, such as #A4K, also
inside code and words. Only IDs of items in your store count. Without a file, or
with -, it reads stdin. Exits with 1 if it finds any, and with 0 if not.
)";

} // namespace

std::size_t count_problems(const Invocation& invocation) {
  const StoreLayout store = open_store(invocation);
  const Problems problems = find_problems(invocation, load_items(store.items),
                                          store, RepoCheck::skip);
  return static_cast<std::size_t>(
      std::ranges::count_if(problems.findings, [](const Finding& finding) {
        return finding.severity != Severity::note;
      }));
}

Command check_command() {
  return {.name = "check",
          .flags = check_flags,
          .handler = check,
          .usage = check_usage,
          .details = check_details};
}

} // namespace jumpring
