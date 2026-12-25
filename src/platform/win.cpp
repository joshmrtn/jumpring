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
#include <map>
#include <memory>
#include <optional>
#include <ratio>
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

std::map<std::string, std::string, std::less<>> utf8_env() {
  // One block of text: NAME=value, a zero character, the next one, and an
  // empty one at the end.
  const std::unique_ptr<wchar_t, FreeEnv> block(GetEnvironmentStringsW());
  if (!block) {
    throw_last_error("can't read the environment");
  }
  std::map<std::string, std::string, std::less<>> env;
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

  std::string text;
  std::array<char, 16384> buffer;
  while (true) {
    DWORD count = 0;
    if (ReadFile(file.get(), buffer.data(), DWORD{buffer.size()}, &count,
                 nullptr) == 0) {
      throw_last_error("can't read file");
    }
    if (count == 0) {
      return text;
    }
    text.append(buffer.data(), count);
  }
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

} // namespace jumpring

#endif
