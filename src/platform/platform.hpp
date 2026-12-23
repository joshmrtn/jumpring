#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Everything that differs between Windows and POSIX. Each function is
// implemented twice, in win.cpp and posix.cpp.
//
// Failures throw std::system_error. Its code compares equal to the portable
// std::errc values on both: std::errc::no_such_file_or_directory when the
// file or directory doesn't exist.
namespace jumpring {

// The file's bytes, unchanged: CRLF stays CRLF.
std::string read_file(const std::filesystem::path& path);

struct DirEntry {
  std::string name; // UTF-8, without the directory
  // When the file last changed, in the system's own unit and epoch. Only
  // good for comparing with an earlier value from the same machine.
  std::int64_t mtime = 0;
  std::uint64_t size = 0; // in bytes
};

// The files directly in `dir`, in no particular order. Leaves out
// subdirectories.
std::vector<DirEntry> list_dir(const std::filesystem::path& dir);

} // namespace jumpring
