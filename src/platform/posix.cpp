// The POSIX half of platform.hpp. Empty on Windows.
#ifndef _WIN32

#include "platform/platform.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace jumpring {

namespace {

// Call this right after the failed call: anything in between, even a
// destructor, can change errno.
[[noreturn]] void throw_errno(const char* what) {
  throw std::system_error(errno, std::generic_category(), what);
}

// Closes a file descriptor at the end of the scope.
class File {
public:
  explicit File(int descriptor) : raw_(descriptor) {}
  ~File() {
    if (valid()) {
      close(raw_);
    }
  }
  File(const File&) = delete;
  File& operator=(const File&) = delete;

  [[nodiscard]] bool valid() const { return raw_ != -1; }
  [[nodiscard]] int get() const { return raw_; }

private:
  int raw_;
};

struct CloseDir {
  void operator()(DIR* dir) const { closedir(dir); }
};

} // namespace

struct FileLock {
  File file; // closing it releases the lock
};

void ReleaseLock::operator()(FileLock* lock) const { delete lock; }

std::vector<std::string> utf8_args(int argc, const char* const* argv) {
  // A program can be started without even its own name.
  return argc < 1 ? std::vector<std::string>{}
                  : std::vector<std::string>(argv + 1, argv + argc);
}

std::map<std::string, std::string, std::less<>> utf8_env() {
  std::map<std::string, std::string, std::less<>> env;
  for (char** entry = environ; *entry != nullptr; ++entry) {
    const std::string_view text = *entry;
    const std::size_t equals = text.find('=');
    if (equals != std::string_view::npos) {
      env.emplace(text.substr(0, equals), text.substr(equals + 1));
    }
  }
  return env;
}

std::filesystem::path home_dir() {
  const char* const home = std::getenv("HOME");
  return home == nullptr ? "" : home;
}

void init_console() {}

bool is_terminal(std::FILE* stream) { return isatty(fileno(stream)) == 1; }

std::string read_file(const std::filesystem::path& path) {
  // O_CLOEXEC: programs jr starts (git, the editor) don't inherit the file.
  const File file(open(path.c_str(), O_RDONLY | O_CLOEXEC));
  if (!file.valid()) {
    throw_errno("can't open file");
  }

  std::string text;
  std::array<char, 16384> buffer;
  while (true) {
    const ssize_t count = read(file.get(), buffer.data(), buffer.size());
    if (count == -1) {
      if (errno == EINTR) { // interrupted by a signal: try again
        continue;
      }
      throw_errno("can't read file");
    }
    if (count == 0) {
      return text;
    }
    text.append(buffer.data(), static_cast<std::size_t>(count));
  }
}

void write_file(const std::filesystem::path& path, std::string_view text,
                const std::filesystem::path& like) {
  struct stat info{};
  const bool copy_mode = !like.empty() && stat(like.c_str(), &info) == 0;
  // 0666 is what programs normally ask for; the user's umask takes away from
  // it, usually leaving 0644. 0600 keeps others out until fchmod() below.
  const mode_t mode = copy_mode ? 0600 : 0666;
  const File file(
      open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode));
  if (!file.valid()) {
    throw_errno("can't create file");
  }
  if (copy_mode) {
    // The umask doesn't apply to fchmod(). Some file systems (FAT, network
    // drives) refuse it. That's no reason not to save: the file is then at
    // most as open as the file system makes every file.
    static_cast<void>(fchmod(file.get(), info.st_mode & 0777U));
  }

  while (!text.empty()) {
    // write() may take only part of the text.
    const ssize_t count = write(file.get(), text.data(), text.size());
    if (count == -1) {
      if (errno == EINTR) {
        continue;
      }
      throw_errno("can't write file");
    }
    text.remove_prefix(static_cast<std::size_t>(count));
  }

  while (fsync(file.get()) == -1) {
    if (errno != EINTR) {
      throw_errno("can't write file");
    }
  }
}

void rename_replace(const std::filesystem::path& from,
                    const std::filesystem::path& to,
                    const std::function<void()>& check) {
  check();
  if (std::rename(from.c_str(), to.c_str()) == -1) {
    throw_errno("can't replace file");
  }
}

void create_private_dir(const std::filesystem::path& path) {
  // 0700: everything for the owner, nothing for anyone else. Setting it while
  // creating the directory leaves no moment when others can get in.
  if (mkdir(path.c_str(), 0700) == -1 && errno != EEXIST) {
    throw_errno("can't create directory");
  }
}

std::int64_t file_time(std::chrono::system_clock::time_point time) {
  return std::chrono::nanoseconds(time.time_since_epoch()).count();
}

std::vector<DirEntry> list_dir(const std::filesystem::path& dir) {
  const std::unique_ptr<DIR, CloseDir> stream(opendir(dir.c_str()));
  if (!stream) {
    throw_errno("can't list directory");
  }

  std::vector<DirEntry> entries;
  while (true) {
    // readdir() returns null both at the end and on an error. Only an error
    // sets errno.
    errno = 0;
    const dirent* entry = readdir(stream.get());
    if (entry == nullptr) {
      if (errno != 0) {
        throw_errno("can't list directory");
      }
      return entries;
    }
    struct stat info{};
    if (fstatat(dirfd(stream.get()), entry->d_name, &info, 0) == -1) {
      // Deleted since readdir() saw it, or a symlink to nothing.
      if (errno == ENOENT) {
        continue;
      }
      throw_errno("can't list directory");
    }
    if (S_ISDIR(info.st_mode)) {
      continue;
    }
    constexpr std::int64_t second = 1'000'000'000; // in nanoseconds
    entries.push_back(
        {.name = entry->d_name,
         .mtime = info.st_mtim.tv_sec * second + info.st_mtim.tv_nsec,
         .size = static_cast<std::uint64_t>(info.st_size)});
  }
}

FileLockPtr try_lock_file(const std::filesystem::path& path) {
  FileLockPtr lock(new FileLock{
      File(open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0666))});
  if (!lock->file.valid()) {
    throw_errno("can't open lock file");
  }
  // LOCK_NB: don't wait for the lock.
  if (flock(lock->file.get(), LOCK_EX | LOCK_NB) == -1) {
    if (errno == EWOULDBLOCK) {
      return nullptr;
    }
    throw_errno("can't lock file");
  }
  return lock;
}

} // namespace jumpring

#endif
