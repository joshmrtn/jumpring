#include "store/lock.hpp"

#include "core/error.hpp"

#include <chrono>
#include <filesystem>
#include <thread>

namespace jumpring {

WriteLock::WriteLock(const std::filesystem::path& file,
                     std::chrono::milliseconds timeout)
    : lock_(try_lock_file(file)) {
  // steady_clock only measures how long something takes. Unlike the system's
  // time, it never jumps.
  using Clock = std::chrono::steady_clock;
  const Clock::time_point deadline = Clock::now() + timeout;
  while (!lock_) {
    if (Clock::now() >= deadline) {
      throw JrError("another jumpring process is still writing; try again",
                    ExitCode::busy);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    lock_ = try_lock_file(file);
  }
}

} // namespace jumpring
