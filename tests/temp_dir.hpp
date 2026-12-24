#pragma once

#include "doctest/doctest.h"

#include <filesystem>
#include <random>
#include <string>
#include <system_error>

// A new, empty directory, deleted with its contents at the end of the test.
class TempDir {
public:
  TempDir()
      : root_(std::filesystem::temp_directory_path() /
              ("jumpring-test-" + std::to_string(std::random_device{}()))) {
    REQUIRE(
        std::filesystem::create_directory(root_)); // false if it already exists
  }
  ~TempDir() {
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;

  [[nodiscard]] const std::filesystem::path& path() const { return root_; }

private:
  std::filesystem::path root_;
};
