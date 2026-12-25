#pragma once

#include <filesystem>
#include <string_view>

// The tests of run_process() need a program to start that behaves the same on
// every system. That's the test program itself: with this as its first
// argument, it runs child_main() instead of the tests.
constexpr std::string_view child_flag = "--as-child";

// What the child does; see process_test.cpp.
int child_main(int argc, const char* const* argv);

// Where the running test program is.
std::filesystem::path test_program();
