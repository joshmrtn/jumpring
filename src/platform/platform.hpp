#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Everything that differs between Windows and POSIX. Each function is
// implemented twice, in win.cpp and posix.cpp.
//
// Failures throw std::system_error. Its code compares equal to the portable
// std::errc values on both: std::errc::no_such_file_or_directory when the
// file or directory doesn't exist.
namespace jumpring {

// The program's arguments in UTF-8, without its name. Pass what main() got.
// Windows ignores that and asks the system, since main() gets the arguments in
// an old encoding that can't hold every character.
std::vector<std::string> utf8_args(int argc, const char* const* argv);

// Environment variables, in UTF-8.
using Environment = std::map<std::string, std::string, std::less<>>;

// Those of this process.
Environment utf8_env();

// The user's own directory, or an empty path if the system doesn't say. Windows
// uses USERPROFILE and ignores HOME, which only some shells set.
std::filesystem::path home_dir();

// Makes stdin, stdout and stderr pass bytes through unchanged, and the console
// show UTF-8. Call it before using any of them. Only does something on Windows.
//
// The console's encoding belongs to the terminal and outlives the program, so
// it's put back at exit. Flush stdout and stderr before that.
void init_console();

// Whether a person is at the other end of `stream`, not a file or a pipe.
bool is_terminal(std::FILE* stream);

// The file's bytes, unchanged: CRLF stays CRLF.
std::string read_file(const std::filesystem::path& path);

// Creates the file, or overwrites it, with exactly these bytes. Returns once
// they're on the disk itself, so that they survive a power loss.
//
// Not atomic: a reader can see half of it, and a failure can leave half of it
// behind. To replace a file others may read, use atomic_write() from
// store/fs.hpp.
//
// On POSIX, if the file `like` exists, the written file gets its permissions
// (read, write and execute; not its owner or group), before any text is in it.
// Windows ignores `like`.
void write_file(const std::filesystem::path& path, std::string_view text,
                const std::filesystem::path& like = {});

// Renames the file `from` to `to`, replacing `to` if it exists. Atomic: a
// reader of `to` gets the whole old file or the whole new one. Both must be on
// the same drive. On failure, both files are as they were.
//
// On Windows this waits up to a second for other programs (Microsoft Defender,
// the search indexer) to let go of the files.
//
// Calls `check` right before every attempt, so that it can look at `to` again
// after a wait. If it throws, nothing is renamed and the caller gets the
// exception; except that a std::system_error saying a file is in use counts as
// a failed attempt.
void rename_replace(
    const std::filesystem::path& from, const std::filesystem::path& to,
    const std::function<void()>& check = [] {});

// Creates the directory, or does nothing if `path` already exists. Its parent
// must exist.
//
// On POSIX, only the owner can open the new directory, so other users can't
// reach anything in it, whatever the permissions of the files. On Windows, it
// gets its parent's permissions, as usual: a user's own folder is already
// closed to other users.
void create_private_dir(const std::filesystem::path& path);

// Whether two absolute paths are spelled the same, going by the system's rules.
// Windows ignores upper and lower case, also in letters like É, and takes
// either slash. POSIX compares exactly. Two names of one file (a symlink, say)
// are different paths.
//
// Windows can make single directories case-sensitive, mostly for WSL. So if
// only the case differs, this looks on the disk whether both lead to the same
// place. If neither exists, they count as the same.
bool same_path(const std::filesystem::path& a, const std::filesystem::path& b);

struct DirEntry {
  std::string name; // UTF-8, without the directory
  // When the file last changed, in the system's own unit and epoch. Only
  // good for comparing with an earlier value from the same machine.
  std::int64_t mtime = 0;
  std::uint64_t size = 0; // in bytes
};

// This moment in the unit and epoch of DirEntry::mtime.
std::int64_t file_time(std::chrono::system_clock::time_point time);

// The files directly in `dir`, in no particular order. Leaves out
// subdirectories, and symlinks to nothing. Another symlink gets the time and
// size of the file it points to.
//
// On Windows, a file with several hard links can have an old time and size
// here, if it was changed through another one: NTFS keeps a copy of them with
// each name, and only updates the one that was used.
std::vector<DirEntry> list_dir(const std::filesystem::path& dir);

// A lock on a file, held for as long as this exists. What's inside differs per
// system, so FileLock is defined in win.cpp and posix.cpp. Code that only sees
// the declaration can't delete one, hence the separate deleter.
struct FileLock;
struct ReleaseLock {
  void operator()(FileLock* lock) const;
};
using FileLockPtr = std::unique_ptr<FileLock, ReleaseLock>;

// Locks the file, creating it if needed. Returns null right away if someone
// else has the lock, whether in another process or in this one. The system
// releases the lock when the process ends, even after a crash.
//
// The lock only keeps out others who call this. Never delete the file: someone
// could then lock a new one while the old one is still locked.
FileLockPtr try_lock_file(const std::filesystem::path& path);

struct ProcessResult {
  int exit_code = 0;
  std::string output; // stdout and stderr together, in the order written
};

// Runs a program and waits until it's done. Its stdin is empty. No shell is
// involved, so the arguments arrive exactly as they are here.
//
// `program` is a path, or a name to look up in jr's own PATH. Windows would
// also look in the current directory, which can be a cloned repo with a program
// of that name in it. This doesn't, unless PATH has it by name.
//
// `env` is all the program gets: to change something, change a copy of
// utf8_env().
//
// Throws std::system_error if the program can't be started, but not for an exit
// code other than 0.
ProcessResult run_process(const std::string& program,
                          const std::vector<std::string>& args,
                          const Environment& env = utf8_env());

} // namespace jumpring
