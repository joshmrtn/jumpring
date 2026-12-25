// The POSIX half of platform.hpp. Empty on Windows.
#ifndef _WIN32

#include "platform/platform.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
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

// Reads until the end of a file, or until everyone has closed the other end of
// a pipe.
std::string read_all(int file) {
  std::string text;
  std::array<char, 16384> buffer;
  while (true) {
    const ssize_t count = read(file, buffer.data(), buffer.size());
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

// What a new program's stdin, stdout and stderr are.
class SpawnFiles {
public:
  SpawnFiles() { check(posix_spawn_file_actions_init(&raw_)); }
  ~SpawnFiles() { posix_spawn_file_actions_destroy(&raw_); }
  SpawnFiles(const SpawnFiles&) = delete;
  SpawnFiles& operator=(const SpawnFiles&) = delete;

  void copy(int from, int to) {
    check(posix_spawn_file_actions_adddup2(&raw_, from, to));
  }
  void open_for_reading(int descriptor, const char* path) {
    check(
        posix_spawn_file_actions_addopen(&raw_, descriptor, path, O_RDONLY, 0));
  }
  [[nodiscard]] const posix_spawn_file_actions_t* get() const { return &raw_; }

  // The posix_spawn functions return their error instead of setting errno.
  static void check(int error) {
    if (error != 0) {
      throw std::system_error(error, std::generic_category(),
                              "can't start program");
    }
  }

private:
  posix_spawn_file_actions_t raw_{};
};

// For the system, which wants char* but doesn't change the text. Ends with a
// null pointer. Only valid as long as `texts` is.
std::vector<char*> pointers(const std::vector<std::string>& texts) {
  std::vector<char*> result;
  result.reserve(texts.size() + 1);
  for (const std::string& text : texts) {
    result.push_back(const_cast<char*>(text.c_str()));
  }
  result.push_back(nullptr);
  return result;
}

// Starts a program that writes its stdout and stderr to `output`.
pid_t start_process(const std::string& program,
                    const std::vector<std::string>& args,
                    const Environment& env, int output) {
  std::vector<std::string> argv = {program};
  argv.insert(argv.end(), args.begin(), args.end());
  std::vector<std::string> variables;
  variables.reserve(env.size());
  for (const auto& [name, value] : env) {
    std::string variable = name;
    variable += '=';
    variable += value;
    variables.push_back(std::move(variable));
  }

  SpawnFiles files;
  files.copy(output, STDOUT_FILENO);
  files.copy(output, STDERR_FILENO);
  // Last: `output` itself can be 0 if jr was started without a stdin.
  files.open_for_reading(STDIN_FILENO, "/dev/null");

  // The p means: look it up in PATH if there's no slash in it.
  pid_t process = 0;
  SpawnFiles::check(posix_spawnp(&process, program.c_str(), files.get(),
                                 nullptr, pointers(argv).data(),
                                 pointers(variables).data()));
  return process;
}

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

Environment utf8_env() {
  Environment env;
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

  return read_all(file.get());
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

bool same_path(const std::filesystem::path& a, const std::filesystem::path& b) {
  return a == b;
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

ProcessResult run_process(const std::string& program,
                          const std::vector<std::string>& args,
                          const Environment& env) {
  // If jr's parent ignores this signal, so does jr, and then the system throws
  // the program's exit code away.
  std::signal(SIGCHLD, SIG_DFL);

  std::array<int, 2> ends{};
  // O_CLOEXEC: the program only gets the copies that start_process() makes.
  if (pipe2(ends.data(), O_CLOEXEC) == -1) {
    throw_errno("can't create pipe");
  }
  const File from_program(ends[0]);
  const pid_t process = [&] {
    // Closed as soon as the program has its own copy. The pipe only ends once
    // nobody can write to it any more.
    const File to_jr(ends[1]);
    return start_process(program, args, env, to_jr.get());
  }();

  // Read first, then wait: a program stops when the pipe is full.
  ProcessResult result{.output = read_all(from_program.get())};
  int status = 0;
  while (waitpid(process, &status, 0) == -1) {
    if (errno != EINTR) {
      throw_errno("can't wait for program");
    }
  }
  // A program that was killed has no exit code. Shells use this number then.
  result.exit_code =
      WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  return result;
}

} // namespace jumpring

#endif
