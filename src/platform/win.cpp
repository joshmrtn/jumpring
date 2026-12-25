// The Windows half of platform.hpp. Empty on other systems.
#ifdef _WIN32

#include "platform/platform.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Needs windows.h before it.
#include <shellapi.h>

#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <ratio>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

// Call this right after the failed call: anything in between, even a
// destructor, can change GetLastError().
[[noreturn]] void throw_last_error(const char* what) {
  const auto code = static_cast<int>(GetLastError());
  throw std::system_error(code, std::system_category(), what);
}

// Other programs may read, write, and rename or delete a file jr has open.
constexpr DWORD share_all =
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

// Closes a handle at the end of the scope. Files and directory searches have
// different close functions, so that's a parameter.
template <auto Close> class Handle {
public:
  explicit Handle(HANDLE handle) : raw_(handle) {}
  ~Handle() {
    if (valid()) {
      Close(raw_);
    }
  }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;

  [[nodiscard]] bool valid() const { return raw_ != INVALID_HANDLE_VALUE; }
  [[nodiscard]] HANDLE get() const { return raw_; }

private:
  HANDLE raw_;
};

// Windows allows file names that aren't valid UTF-16. Their bad parts become
// U+FFFD, so that one odd name doesn't make the whole directory unreadable.
std::string to_utf8(const wchar_t* text) {
  // A length of -1 means `text` ends at its zero character, which then counts
  // towards the size.
  const int size =
      WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
  std::string result(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr,
                      nullptr);
  result.pop_back(); // the zero character
  return result;
}

std::wstring to_wide(const std::string& text) {
  const int size =
      MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
  std::wstring result(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), size);
  result.pop_back(); // the zero character
  return result;
}

// Windows hands out these blocks of memory, each with its own way to free it.
struct FreeArgs {
  void operator()(LPWSTR* args) const { LocalFree(static_cast<void*>(args)); }
};
struct FreeEnv {
  void operator()(wchar_t* block) const { FreeEnvironmentStringsW(block); }
};

// Windows splits 64-bit numbers into two 32-bit halves.
std::uint64_t join(DWORD high, DWORD low) {
  return (std::uint64_t{high} << 32U) | low;
}

DirEntry dir_entry(const wchar_t* name, const FILETIME& time, DWORD size_high,
                   DWORD size_low) {
  return {.name = to_utf8(name),
          .mtime = static_cast<std::int64_t>(
              join(time.dwHighDateTime, time.dwLowDateTime)),
          .size = join(size_high, size_low)};
}

bool is_symlink(const WIN32_FIND_DATAW& data) {
  // A reparse point is a file that Windows treats in a special way.
  // dwReserved0 then says which kind it is.
  return (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 &&
         data.dwReserved0 == IO_REPARSE_TAG_SYMLINK;
}

// The entry for a symlink, with the time and size of the file it points to: a
// directory listing has those of the link itself. Nothing if it points to
// nothing.
std::optional<DirEntry> follow_symlink(const std::filesystem::path& dir,
                                       const WIN32_FIND_DATAW& data) {
  const Handle<CloseHandle> file(CreateFileW(
      (dir / data.cFileName).c_str(), FILE_READ_ATTRIBUTES, share_all, nullptr,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
  if (!file.valid()) {
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
      return std::nullopt;
    }
    throw_last_error("can't follow symlink");
  }
  BY_HANDLE_FILE_INFORMATION info;
  if (GetFileInformationByHandle(file.get(), &info) == 0) {
    throw_last_error("can't follow symlink");
  }
  return dir_entry(data.cFileName, info.ftLastWriteTime, info.nFileSizeHigh,
                   info.nFileSizeLow);
}

// Reads until the end of a file, or until everyone has closed the other end of
// a pipe.
std::string read_all(HANDLE file) {
  std::string text;
  std::array<char, 16384> buffer;
  while (true) {
    DWORD count = 0;
    if (ReadFile(file, buffer.data(), DWORD{buffer.size()}, &count, nullptr) ==
        0) {
      if (GetLastError() == ERROR_BROKEN_PIPE) { // the end of a pipe
        return text;
      }
      throw_last_error("can't read file");
    }
    if (count == 0) {
      return text;
    }
    text.append(buffer.data(), count);
  }
}

// The full path of a program, looked up in PATH if it's only a name.
// CreateProcessW can look it up too, but starts in the current directory.
std::wstring find_program(const std::string& program) {
  const std::wstring name = to_wide(program);
  // SearchPathW takes an empty entry for the current directory. PATH often has
  // one by accident: two semicolons in a row, or one at the start.
  std::wstring dirs;
  const wchar_t* const path = _wgetenv(L"PATH");
  std::wistringstream entries(path == nullptr ? L"" : path);
  for (std::wstring dir; std::getline(entries, dir, L';');) {
    if (!dir.empty()) {
      dirs += dirs.empty() ? L"" : L";";
      dirs += dir;
    }
  }
  std::wstring result(MAX_PATH, L'\0');
  while (true) {
    const DWORD size =
        SearchPathW(dirs.c_str(), name.c_str(), L".exe",
                    static_cast<DWORD>(result.size()), result.data(), nullptr);
    if (size == 0) {
      throw_last_error("can't find program");
    }
    const bool fits = size < result.size();
    result.resize(size); // if it didn't fit, this is how much room it needs
    if (fits) {
      return result;
    }
  }
}

// Adds an argument to a command line. A Windows program gets its arguments as
// one text and splits it up itself, by these rules: quotes keep blanks
// together, \" is a quote, and backslashes are special only before a quote,
// where each needs another one in front.
void add_argument(std::wstring& command_line, const std::wstring& arg) {
  if (!command_line.empty()) {
    command_line += L' ';
  }
  command_line += L'"';
  std::size_t backslashes = 0; // right before the current character
  for (const wchar_t c : arg) {
    if (c == L'"') {
      command_line.append(backslashes + 1, L'\\');
    }
    backslashes = c == L'\\' ? backslashes + 1 : 0;
    command_line += c;
  }
  command_line.append(backslashes, L'\\'); // the closing quote comes next
  command_line += L'"';
}

// The variables as CreateProcessW wants them: NAME=value, a zero character, the
// next one, and an extra zero character at the end. Sorted without regard to
// case, which Windows asks for.
std::wstring env_block(const Environment& env) {
  std::vector<std::pair<std::wstring, std::wstring>> variables;
  variables.reserve(env.size());
  for (const auto& [name, value] : env) {
    variables.emplace_back(to_wide(name), to_wide(value));
  }
  std::ranges::sort(variables, [](const auto& a, const auto& b) {
    return CompareStringOrdinal(a.first.c_str(), -1, b.first.c_str(), -1,
                                TRUE) == CSTR_LESS_THAN;
  });
  std::wstring block;
  for (const auto& [name, value] : variables) {
    block += name;
    block += L'=';
    block += value;
    block += L'\0';
  }
  if (block.empty()) {
    block += L'\0'; // the end of a variable, even if there are none
  }
  block += L'\0';
  return block;
}

// Starts a program that writes its stdout and stderr to `output`. Returns its
// process handle, for the caller to close.
HANDLE start_process(const std::string& program,
                     const std::vector<std::string>& args,
                     const Environment& env, HANDLE output) {
  const std::wstring path = find_program(program);
  std::wstring command_line;
  add_argument(command_line, path);
  for (const std::string& arg : args) {
    add_argument(command_line, to_wide(arg));
  }

  // A program only gets the handles that are marked as inheritable. The files
  // jr opens elsewhere aren't.
  SECURITY_ATTRIBUTES inheritable{.nLength = sizeof(SECURITY_ATTRIBUTES),
                                  .lpSecurityDescriptor = nullptr,
                                  .bInheritHandle = TRUE};
  const Handle<CloseHandle> input(CreateFileW(L"NUL", GENERIC_READ, share_all,
                                              &inheritable, OPEN_EXISTING, 0,
                                              nullptr));
  if (!input.valid()) {
    throw_last_error("can't open NUL");
  }
  if (SetHandleInformation(output, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) ==
      0) {
    throw_last_error("can't start program");
  }

  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = input.get();
  startup.hStdOutput = output;
  startup.hStdError = output;
  PROCESS_INFORMATION process{};
  std::wstring variables = env_block(env);
  // data(): Windows wants to be able to change the command line.
  if (CreateProcessW(path.c_str(), command_line.data(), nullptr, nullptr, TRUE,
                     CREATE_UNICODE_ENVIRONMENT, variables.data(), nullptr,
                     &startup, &process) == 0) {
    throw_last_error("can't start program");
  }
  CloseHandle(process.hThread);
  return process.hProcess;
}

// One attempt at rename_replace(). Returns ERROR_SUCCESS or what went wrong.
DWORD try_rename(const std::filesystem::path& from,
                 const std::filesystem::path& to) {
  // DELETE is the permission to rename, too.
  const Handle<CloseHandle> file(CreateFileW(from.c_str(), DELETE, share_all,
                                             nullptr, OPEN_EXISTING,
                                             FILE_ATTRIBUTE_NORMAL, nullptr));
  if (!file.valid()) {
    return GetLastError();
  }

  // FILE_RENAME_INFO ends in the new name: an array declared with one element,
  // but really as long as the name. So it needs a buffer with extra room.
  const std::wstring& name = to.native();
  const std::size_t name_size = name.size() * sizeof(wchar_t);
  std::vector<std::byte> buffer(sizeof(FILE_RENAME_INFO) + name_size);
  auto* info = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
  info->Flags =
      FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
  info->FileNameLength = static_cast<DWORD>(name_size);
  std::memcpy(info->FileName, name.data(), name_size);

  // POSIX semantics: works while others have `to` open, if they share delete.
  // They keep reading the old file.
  if (SetFileInformationByHandle(file.get(), FileRenameInfoEx, info,
                                 static_cast<DWORD>(buffer.size())) != 0) {
    return ERROR_SUCCESS;
  }
  const DWORD error = GetLastError();
  if (error == ERROR_SHARING_VIOLATION) {
    return error;
  }
  // Older Windows versions and other file systems than NTFS don't have that
  // kind of rename, and don't agree on the error for it. So after any other
  // error, try the ordinary one.
  if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0) {
    return ERROR_SUCCESS;
  }
  return GetLastError();
}

// Whether the error can mean that another program has the file open.
//
// Reading a part of a file that's locked is a "lock violation". MoveFileExW
// reports an open file as "access denied". That can also mean a read-only file
// or a directory, where waiting is no use, but there's no telling them apart.
bool maybe_busy(const std::error_code& error) {
  return error.category() == std::system_category() &&
         (error.value() == ERROR_SHARING_VIOLATION ||
          error.value() == ERROR_LOCK_VIOLATION ||
          error.value() == ERROR_ACCESS_DENIED);
}

} // namespace

struct FileLock {
  Handle<CloseHandle> file;
};

void ReleaseLock::operator()(FileLock* lock) const {
  // Closing the file would release the lock too, but maybe not at once.
  OVERLAPPED start{};
  UnlockFileEx(lock->file.get(), 0, 1, 0, &start);
  delete lock;
}

std::vector<std::string> utf8_args(int, const char* const*) {
  int count = 0;
  const std::unique_ptr<LPWSTR, FreeArgs> args(
      CommandLineToArgvW(GetCommandLineW(), &count));
  if (!args) {
    throw_last_error("can't read the arguments");
  }
  std::vector<std::string> result;
  for (int i = 1; i < count; ++i) {
    result.push_back(to_utf8(args.get()[i]));
  }
  return result;
}

Environment utf8_env() {
  // One block of text: NAME=value, a zero character, the next one, and an
  // empty one at the end.
  const std::unique_ptr<wchar_t, FreeEnv> block(GetEnvironmentStringsW());
  if (!block) {
    throw_last_error("can't read the environment");
  }
  Environment env;
  for (const wchar_t* entry = block.get(); *entry != L'\0';
       entry += std::wcslen(entry) + 1) {
    const std::string text = to_utf8(entry);
    // Windows keeps each drive's current directory in a hidden variable, whose
    // name starts with a =.
    const std::size_t equals = text.find('=');
    if (equals != 0 && equals != std::string::npos) {
      env.emplace(text.substr(0, equals), text.substr(equals + 1));
    }
  }
  return env;
}

std::filesystem::path home_dir() {
  const wchar_t* const home = _wgetenv(L"USERPROFILE");
  return home == nullptr ? L"" : home;
}

void init_console() {
  // By default, Windows turns LF into CRLF on the way out, and back on the way
  // in.
  for (std::FILE* stream : {stdin, stdout, stderr}) {
    _setmode(_fileno(stream), _O_BINARY);
  }

  static UINT old_encoding = 0;
  old_encoding = GetConsoleOutputCP(); // 0 if there is no console
  if (old_encoding != 0 && old_encoding != CP_UTF8 &&
      SetConsoleOutputCP(CP_UTF8) != 0) {
    std::atexit([] { SetConsoleOutputCP(old_encoding); });
  }
}

bool is_terminal(std::FILE* stream) {
  // Not _isatty(): that's also true for NUL.
  // _get_osfhandle() returns the handle as a number.
  // NOLINTNEXTLINE(performance-no-int-to-ptr)
  const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stream)));
  DWORD mode = 0;
  return GetConsoleMode(handle, &mode) != 0;
}

std::string read_file(const std::filesystem::path& path) {
  // Sharing everything, delete included, lets other processes replace the
  // file while it's being read here. std::ifstream doesn't share delete.
  const Handle<CloseHandle> file(
      CreateFileW(path.c_str(), GENERIC_READ, share_all, nullptr, OPEN_EXISTING,
                  FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
  if (!file.valid()) {
    throw_last_error("can't open file");
  }

  return read_all(file.get());
}

void write_file(const std::filesystem::path& path, std::string_view text,
                const std::filesystem::path& /*like*/) {
  const Handle<CloseHandle> file(CreateFileW(path.c_str(), GENERIC_WRITE,
                                             share_all, nullptr, CREATE_ALWAYS,
                                             FILE_ATTRIBUTE_NORMAL, nullptr));
  if (!file.valid()) {
    throw_last_error("can't create file");
  }

  while (!text.empty()) {
    // WriteFile takes a 32-bit size, so a huge text goes in pieces.
    constexpr std::size_t max_piece = std::size_t{1} << 30U;
    const auto size = static_cast<DWORD>(std::min(text.size(), max_piece));
    DWORD count = 0;
    if (WriteFile(file.get(), text.data(), size, &count, nullptr) == 0) {
      throw_last_error("can't write file");
    }
    text.remove_prefix(count);
  }

  if (FlushFileBuffers(file.get()) == 0) {
    throw_last_error("can't write file");
  }
}

void rename_replace(const std::filesystem::path& from,
                    const std::filesystem::path& to,
                    const std::function<void()>& check) {
  constexpr ULONGLONG patience = 1000; // in milliseconds
  const ULONGLONG start = GetTickCount64();
  while (true) {
    try {
      check();
      const DWORD error = try_rename(from, to);
      if (error == ERROR_SUCCESS) {
        return;
      }
      throw std::system_error(static_cast<int>(error), std::system_category(),
                              "can't replace file");
    } catch (const std::system_error& error) {
      if (!maybe_busy(error.code()) || GetTickCount64() - start >= patience) {
        throw;
      }
    }
    Sleep(10);
  }
}

void create_private_dir(const std::filesystem::path& path) {
  if (CreateDirectoryW(path.c_str(), nullptr) == 0 &&
      GetLastError() != ERROR_ALREADY_EXISTS) {
    throw_last_error("can't create directory");
  }
}

bool same_path(const std::filesystem::path& a, const std::filesystem::path& b) {
  std::filesystem::path left = a;
  std::filesystem::path right = b;
  left.make_preferred(); // turns / into a backslash
  right.make_preferred();
  // Compares as the file system does, whatever the user's language. A length of
  // -1 means that the text ends at its zero character.
  if (CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) !=
      CSTR_EQUAL) {
    return false;
  }
  if (left == right) {
    return true;
  }
  // Only the case differs. That matters in some directories, so see whether
  // both names lead to the same place.
  std::error_code error;
  const bool same = std::filesystem::equivalent(left, right, error);
  if (!error) {
    return same;
  }
  // At least one doesn't exist. If the other does, they're different names.
  return std::filesystem::exists(left, error) ==
         std::filesystem::exists(right, error);
}

std::int64_t file_time(std::chrono::system_clock::time_point time) {
  // FILETIME counts from 1601 in steps of 100 ns, and system_clock from 1970.
  using Ticks = std::chrono::duration<std::int64_t, std::ratio<1, 10'000'000>>;
  constexpr std::chrono::seconds from_1601_to_1970(11'644'473'600);
  // Convert first: this many years don't fit in system_clock's nanoseconds.
  const auto since_1970 =
      std::chrono::duration_cast<Ticks>(time.time_since_epoch());
  return (since_1970 + from_1601_to_1970).count();
}

std::vector<DirEntry> list_dir(const std::filesystem::path& dir) {
  WIN32_FIND_DATAW data;
  // FindExInfoBasic skips the old 8.3 names, and LARGE_FETCH asks for more
  // entries per system call.
  const Handle<FindClose> search(FindFirstFileExW(
      (dir / L"*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
      nullptr, FIND_FIRST_EX_LARGE_FETCH));
  if (!search.valid()) {
    throw_last_error("can't list directory");
  }

  std::vector<DirEntry> entries;
  do {
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      continue; // goes on to FindNextFileW below
    }
    if (!is_symlink(data)) {
      entries.push_back(dir_entry(data.cFileName, data.ftLastWriteTime,
                                  data.nFileSizeHigh, data.nFileSizeLow));
    } else if (auto entry = follow_symlink(dir, data)) {
      entries.push_back(std::move(*entry));
    }
  } while (FindNextFileW(search.get(), &data) != 0);
  if (GetLastError() != ERROR_NO_MORE_FILES) {
    throw_last_error("can't list directory");
  }
  return entries;
}

FileLockPtr try_lock_file(const std::filesystem::path& path) {
  // Not sharing delete: nobody can delete the file while jr has it open.
  FileLockPtr lock(new FileLock{Handle<CloseHandle>(
      CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                  FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                  FILE_ATTRIBUTE_NORMAL, nullptr))});
  if (!lock->file.valid()) {
    throw_last_error("can't open lock file");
  }
  // Windows locks a range of bytes. One byte is enough, as everyone locks the
  // same one; it doesn't have to exist. `start` says where the range begins.
  OVERLAPPED start{};
  if (LockFileEx(lock->file.get(),
                 LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0,
                 &start) == 0) {
    if (GetLastError() == ERROR_LOCK_VIOLATION) {
      return nullptr;
    }
    throw_last_error("can't lock file");
  }
  return lock;
}

ProcessResult run_process(const std::string& program,
                          const std::vector<std::string>& args,
                          const Environment& env) {
  HANDLE read_end = nullptr;
  HANDLE write_end = nullptr;
  if (CreatePipe(&read_end, &write_end, nullptr, 0) == 0) {
    throw_last_error("can't create pipe");
  }
  const Handle<CloseHandle> from_program(read_end);
  const Handle<CloseHandle> process([&] {
    // Closed as soon as the program has its own copy. The pipe only ends once
    // nobody can write to it any more.
    const Handle<CloseHandle> to_jr(write_end);
    return start_process(program, args, env, to_jr.get());
  }());

  // Read first, then wait: a program stops when the pipe is full.
  ProcessResult result{.output = read_all(from_program.get())};
  DWORD exit_code = 0;
  if (WaitForSingleObject(process.get(), INFINITE) == WAIT_FAILED ||
      GetExitCodeProcess(process.get(), &exit_code) == 0) {
    throw_last_error("can't wait for program");
  }
  result.exit_code = static_cast<int>(exit_code);
  return result;
}

} // namespace jumpring

#endif
