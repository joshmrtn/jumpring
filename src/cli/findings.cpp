#include "cli/findings.hpp"

#include "core/error.hpp"
#include "core/id.hpp"
#include "core/validate.hpp"

#include <set>
#include <string>

namespace jumpring {

std::string warning_line(const Finding& finding) {
  return "warning: " + finding.message + " (" + finding.fix + ")\n";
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
    if (finding.severity == Severity::error) {
      // Without the fix, which is for a problem that's already in the store.
      errors.insert("\n  " + finding.message);
    } else if (finding.severity == Severity::warning) {
      if (finding.item && *finding.item != changed) {
        finding.message.insert(0, std::string(finding.item->text()) + ": ");
      }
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

} // namespace jumpring
