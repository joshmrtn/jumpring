// The Windows half of platform.hpp. Empty on other systems.
#ifdef _WIN32

#include "platform/platform.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace jumpring {

namespace {

// Call this right after the failed call: anything in between, even a
// destructor, can change GetLastError().
[[noreturn]] void throw_last_error(const char* what) {
  const auto code = static_cast<int>(GetLastError());
  throw std::system_error(code, std::system_category(), what);
}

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

// Windows splits 64-bit numbers into two 32-bit halves.
std::uint64_t join(DWORD high, DWORD low) {
  return (std::uint64_t{high} << 32U) | low;
}

} // namespace

std::string read_file(const std::filesystem::path& path) {
  // Sharing everything, delete included, lets other processes replace the
  // file while it's being read here. std::ifstream doesn't share delete.
  const Handle<CloseHandle> file(
      CreateFileW(path.c_str(), GENERIC_READ,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                  nullptr, OPEN_EXISTING,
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
    const FILETIME& time = data.ftLastWriteTime;
    entries.push_back({.name = to_utf8(data.cFileName),
                       .mtime = static_cast<std::int64_t>(
                           join(time.dwHighDateTime, time.dwLowDateTime)),
                       .size = join(data.nFileSizeHigh, data.nFileSizeLow)});
  } while (FindNextFileW(search.get(), &data) != 0);
  if (GetLastError() != ERROR_NO_MORE_FILES) {
    throw_last_error("can't list directory");
  }
  return entries;
}

} // namespace jumpring

#endif
