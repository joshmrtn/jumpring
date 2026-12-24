#include "store/lock.hpp"

#include "../temp_dir.hpp"
#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"

#include <chrono>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using jumpring::ExitCode;
using jumpring::JrError;
using jumpring::WriteLock;
using std::chrono::milliseconds;

TEST_CASE("WriteLock holds the lock until it's destroyed") {
  const TempDir dir;
  const fs::path file = dir.path() / "lock";
  {
    const WriteLock lock(file);
    CHECK_FALSE(jumpring::try_lock_file(file));
  }
  CHECK(jumpring::try_lock_file(file));
}

TEST_CASE("WriteLock gives up after the timeout") {
  const TempDir dir;
  const fs::path file = dir.path() / "lock";
  const WriteLock first(file);

  const auto start = std::chrono::steady_clock::now();
  std::optional<ExitCode> code;
  try {
    const WriteLock second(file, milliseconds(50));
  } catch (const JrError& error) {
    code = error.code();
  }
  CHECK(code == ExitCode::busy);
  CHECK(std::chrono::steady_clock::now() - start >= milliseconds(50));
}

TEST_CASE("writers wait for each other") {
  const TempDir dir;
  const fs::path file = dir.path() / "lock";
  const fs::path counter = dir.path() / "counter";
  jumpring::write_file(counter, "0");

  // Each adds 1 to the number in the file. Without the lock, two can read the
  // same number, and one addition is lost.
  std::vector<std::future<void>> writers;
  writers.reserve(4);
  for (int writer = 0; writer < 4; ++writer) {
    writers.push_back(std::async(std::launch::async, [&] {
      for (int i = 0; i < 5; ++i) {
        const WriteLock lock(file, std::chrono::seconds(30));
        const int count = std::stoi(jumpring::read_file(counter));
        std::this_thread::sleep_for(milliseconds(1));
        jumpring::write_file(counter, std::to_string(count + 1));
      }
    }));
  }
  for (std::future<void>& writer : writers) {
    writer.get(); // throws what the writer threw, if it did
  }
  CHECK(jumpring::read_file(counter) == "20");
}
