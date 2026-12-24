#pragma once

#include <filesystem>
#include <functional>
#include <string_view>

namespace jumpring {

// Creates the file, or replaces it, with exactly these bytes. Atomic: a reader
// gets the whole old file or the whole new one, and on failure the old one is
// as it was. Throws std::system_error.
//
// The text first goes into a new file in `temp_dir`, which must exist and be on
// the same drive as `path`. A crash can leave that file behind: its name ends
// in ".tmp", and it's safe to delete once no jumpring process is running.
//
// Two processes can do this at once, to the same file too: the last one wins.
//
// `check` is called right before every attempt to replace the file, and stops
// the write by throwing: see rename_replace().
void atomic_write(
    const std::filesystem::path& path, std::string_view text,
    const std::filesystem::path& temp_dir,
    const std::function<void()>& check = [] {});

} // namespace jumpring
