#include "cli/project_names.hpp"

#include "core/error.hpp"
#include "core/finding.hpp"
#include "core/org_lines.hpp"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace jumpring {

std::optional<std::vector<std::string>> project_names(const Args& args) {
  if (!args.has("--proj") && !args.has("--global")) {
    return std::nullopt;
  }
  bool none = args.has("--global");
  std::vector<std::string> names;
  for (const std::string& text : args.values("--proj")) {
    const std::string name(trim(text));
    if (name.empty()) {
      throw JrError("the project name is empty", ExitCode::invalid);
    }
    if (name == "none") {
      none = true;
    } else if (std::ranges::find(names, name) == names.end()) {
      names.push_back(name);
    }
  }
  if (none && !names.empty()) {
    throw JrError("--global and --proj none mean no project, so they can't be "
                  "used with --proj " +
                      names.front(),
                  ExitCode::invalid);
  }
  return names;
}

void check_known(const ParsedRegistry& registry, const std::string& name) {
  std::set<std::string> known; // sorted, for the message
  for (const Project& project : registry.projects) {
    known.insert(project.name);
  }
  if (known.contains(name)) {
    return;
  }

  std::string message = "there's no project called \"" + name +
                        "\"; projects.org has " +
                        (known.empty() ? "none yet" : "these:");
  for (const std::string& other : known) {
    message += "\n  " + other;
  }
  // The project may be on a line that can't be read.
  for (const Finding& finding : registry.findings) {
    message += "\n" + finding.message + " (" + finding.fix + ")";
  }
  throw JrError(message, ExitCode::invalid);
}

} // namespace jumpring
