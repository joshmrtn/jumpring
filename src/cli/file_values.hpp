#pragma once

#include "cli/args.hpp"
#include "core/file_path.hpp"

#include <filesystem>
#include <vector>

namespace jumpring {

// The paths that --file gives, each one once. Empty for --file none, or without
// the flag. `home` is the user's own directory, or empty if it isn't known.
//
// They're stored in one form, whatever the shell made of them: without "." and
// "..", with forward slashes on Windows, and with ~/ for a full path in `home`,
// since shells replace the ~ themselves.
//
// Throws JrError for a path that can't be stored. Doesn't check that it exists,
// or that its project does.
std::vector<FilePath> file_values(const Args& args,
                                  const std::filesystem::path& home);

} // namespace jumpring
