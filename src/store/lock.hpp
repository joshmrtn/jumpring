#pragma once

#include "platform/platform.hpp"

#include <chrono>
#include <filesystem>

namespace jumpring {

// The right to change the store. Only one WriteLock on the same file exists at
// a time, across all processes. Functions that change the store take one as a
// parameter, so they can't be called without it.
class WriteLock {
public:
  // Waits for the lock while someone else has it. Throws JrError if that takes
  // longer than `timeout`. The lock file is created if needed, but not its
  // directory.
  explicit WriteLock(
      const std::filesystem::path& file,
      std::chrono::milliseconds timeout = std::chrono::seconds(5));

  // Can't be copied or moved: moving would leave one behind without the lock.
  WriteLock(const WriteLock&) = delete;
  WriteLock& operator=(const WriteLock&) = delete;
  ~WriteLock() = default; // releases the lock

private:
  FileLockPtr lock_;
};

} // namespace jumpring
