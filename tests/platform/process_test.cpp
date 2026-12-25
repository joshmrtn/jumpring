#include "platform/platform.hpp"

#include "../temp_dir.hpp"
#include "doctest/doctest.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

using jumpring::is_terminal;
using jumpring::utf8_env;

namespace {

// "é🐸", in UTF-8 and as Windows stores it.
constexpr const char* odd_text = "\xC3\xA9\xF0\x9F\x90\xB8";
#ifdef _WIN32
void set_odd_variable() {
  SetEnvironmentVariableW(L"JR_TEST_ODD", L"\u00E9\U0001F438");
}
#else
void set_odd_variable() { setenv("JR_TEST_ODD", odd_text, 1); }
#endif

} // namespace

TEST_CASE("utf8_env has the variables in UTF-8") {
  set_odd_variable();
  const auto env = utf8_env();
  REQUIRE(env.contains("JR_TEST_ODD"));
  CHECK(env.at("JR_TEST_ODD") == odd_text);
  CHECK_FALSE(env.contains("JR_TEST_MISSING"));
  CHECK_FALSE(env.contains(""));
}

TEST_CASE("home_dir is an existing directory") {
  CHECK(std::filesystem::is_directory(jumpring::home_dir()));
}

TEST_CASE("is_terminal says no to a file and the null device") {
  const TempDir dir;
#ifdef _WIN32
  const char* null_device = "NUL";
#else
  const char* null_device = "/dev/null";
#endif
  for (const std::string& name :
       {(dir.path() / "file").string(), std::string(null_device)}) {
    CAPTURE(name);
    std::FILE* file = std::fopen(name.c_str(), "wb");
    REQUIRE(file != nullptr);
    CHECK_FALSE(is_terminal(file));
    std::fclose(file);
  }
}

#ifndef _WIN32
TEST_CASE("utf8_args leaves out the program's name") {
  const std::array argv = {"jr", "add", "", odd_text};
  CHECK(jumpring::utf8_args(4, argv.data()) ==
        std::vector<std::string>{"add", "", odd_text});
  CHECK(jumpring::utf8_args(1, argv.data()).empty());
  CHECK(jumpring::utf8_args(0, argv.data()).empty());
}
#endif
