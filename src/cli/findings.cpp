#include "cli/findings.hpp"

#include "core/error.hpp"
#include "core/graph.hpp"
#include "core/id.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"
#include "core/validate.hpp"

#include <cstddef>
#include <set>
#include <string>
#include <vector>

namespace jumpring {

std::string warning_line(const Finding& finding) {
  return "warning: " + finding.message + " (" + finding.fix + ")\n";
}

std::string removed_lines(const std::vector<std::string>& removed) {
  std::string lines;
  for (const std::string& value : removed) {
    lines += "removed " + value + ", which jr couldn't read\n";
  }
  return lines;
}

std::string check_change(const Snapshot& before, const Snapshot& after,
                         const Id& changed) {
  std::set<std::string> old_keys;
  for (const Finding& finding : validate(before)) {
    old_keys.insert(finding.key);
  }

  // Sets, because all dependencies on a cycle have the same message.
  std::set<std::string> errors;
  std::set<std::string> warnings;
  for (Finding& finding : validate(after)) {
    if (old_keys.contains(finding.key)) {
      continue;
    }
    if (finding.item && *finding.item != changed) {
      finding.message.insert(0, std::string(finding.item->text()) + ": ");
    }
    if (finding.severity == Severity::error) {
      // Without the fix, which is for a problem that's already in the store.
      errors.insert("\n  " + finding.message);
    } else if (finding.severity == Severity::warning) {
      warnings.insert(warning_line(finding));
    }
  }

  if (!errors.empty()) {
    std::string message = "can't save this:";
    for (const std::string& error : errors) {
      message += error;
    }
    throw JrError(message, ExitCode::invalid);
  }
  std::string lines;
  for (const std::string& warning : warnings) {
    lines += warning;
  }
  return lines;
}

void check_cycle(const Snapshot& snapshot, const PrefixTable& ids,
                 const Id& item, const Id& need) {
  if (item == need) {
    return; // not a cycle to validate(), which has a clearer message
  }
  const std::vector<Id> cycle = Graph(snapshot.items()).would_cycle(item, need);
  if (cycle.empty()) {
    return;
  }
  std::string path = ids.handle(cycle.front());
  std::string commands;
  for (std::size_t i = 1; i < cycle.size(); ++i) {
    path += " -> " + ids.handle(cycle[i]);
    if (i > 1) { // the first dependency is the new one
      commands += (commands.empty() ? "" : ", ") + std::string("jr dep ") +
                  ids.handle(cycle[i - 1]) + " rm " + ids.handle(cycle[i]);
    }
  }
  throw JrError("this would be a cycle: " + path + "; first run" +
                    (cycle.size() > 3 ? " one of: " : ": ") + commands,
                ExitCode::invalid);
}

} // namespace jumpring
