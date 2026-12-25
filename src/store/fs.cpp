#include "store/fs.hpp"

#include "platform/platform.hpp"

#include <filesystem>
#include <functional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>

namespace jumpring {

namespace {

// Random, so that no two writers get the same name. Process IDs wouldn't do:
// containers sharing a store can have the same ones.
std::string temp_name() {
  std::random_device random; // 32 bits per call
  return std::to_string(random()) + "-" + std::to_string(random()) + ".tmp";
}

} // namespace

std::string read_if_exists(const std::filesystem::path& path) {
  try {
    return read_file(path);
  } catch (const std::system_error& error) {
    if (error.code() == std::errc::no_such_file_or_directory) {
      return "";
    }
    throw;
  }
}

void atomic_write(const std::filesystem::path& path, std::string_view text,
                  const std::filesystem::path& temp_dir,
                  const std::function<void()>& check) {
  const std::filesystem::path temp = temp_dir / temp_name();
  try {
    write_file(temp, text, path);
    rename_replace(temp, path, check);
  } catch (...) {
    // If this fails too, report the first error, not this one.
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    throw;
  }
}

} // namespace jumpring
