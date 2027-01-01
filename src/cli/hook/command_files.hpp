#pragma once

#include "cli/run.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

// A file that a command names.
struct CommandFile {
  std::string name; // as in the command, with its variables filled in
  std::filesystem::path path;
};

// The files that exist and could be named in this shell command, each name
// once: every word of it is tried as a path. So it finds them however a program
// gets them, such as --body-file x, body=@x, "$(cat x)" and < x, without
// knowing the program's flags or parsing the shell's language.
//
// Fills in variables that the command sets itself, as in S=/tmp/x; cat $S/y,
// and those of the environment. Misses a file if its path is made in another
// way, such as with a wildcard, or if it's relative and the command changes the
// directory first.
std::vector<CommandFile> find_command_files(const Invocation& there,
                                            std::string_view command);

} // namespace jumpring
