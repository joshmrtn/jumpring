// The test runner's main(); test cases live in the other files.
#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include "child.hpp"

#include <filesystem>
#include <string_view>

namespace {

const char* own_name = nullptr;

} // namespace

std::filesystem::path test_program() {
  return std::filesystem::absolute(own_name);
}

int main(int argc, char** argv) {
  if (argc > 1 && std::string_view(argv[1]) == child_flag) {
    return child_main(argc, argv);
  }
  own_name = argv[0];
  return doctest::Context(argc, argv).run();
}
