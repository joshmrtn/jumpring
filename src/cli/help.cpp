#include "cli/commands.hpp"
#include "cli/run.hpp"

#include <span>
#include <string>
#include <string_view>

namespace jumpring {

namespace {

constexpr std::string_view before_commands =
    R"(jumpring (jr) keeps TODOs and notes for people and AI agents, outside the repo.
Each is an item with an ID, such as A4K.

jr              Count the open items and show the first TODOs that are ready.
)";

constexpr std::string_view after_commands =
    R"(jr help [COMMAND], jr [COMMAND] --help, jr --version
    Show this text, explain a command and its flags, or print jr's version.

DATE is a day such as 2027-01-04, or counted from today: +3d, +2w, +1m, +1y.
In a repo, new items go in its project, and lists show that project and the
global items (those without a project). Elsewhere, both are global.
--proj picks another project, and --local leaves out the global items.
)";

} // namespace

std::string help_text(std::span<const Command> commands) {
  std::string text(before_commands);
  for (const Command& command : commands) {
    if (command.listed) {
      text += command.usage;
    }
  }
  text += after_commands;
  return text;
}

std::string help_text(const Command& command) {
  std::string text(command.usage);
  text += '\n';
  text += command.details;
  return text;
}

} // namespace jumpring
