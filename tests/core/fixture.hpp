#pragma once

#include "doctest/doctest.h"

#include <fstream>
#include <ios>
#include <iterator>
#include <string>

// `make test` runs from the repo root.
inline std::string read_fixture(const std::string& name) {
  CAPTURE(name);
  std::ifstream file("tests/fixtures/" + name, std::ios::binary);
  REQUIRE(file.is_open());
  return {std::istreambuf_iterator<char>(file), {}};
}
