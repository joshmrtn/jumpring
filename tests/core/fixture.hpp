#pragma once

#include "core/id.hpp"
#include "core/org.hpp"

#include "doctest/doctest.h"

#include <cstddef>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

// `make test` runs from the repo root.
inline std::string read_fixture(const std::string& name) {
  CAPTURE(name);
  std::ifstream file("tests/fixtures/" + name, std::ios::binary);
  REQUIRE(file.is_open());
  return {std::istreambuf_iterator<char>(file), {}};
}

// Parses `text` as if its file had the right name: the first JR_ID in it, or
// A48K7QZ2 if that can't be read.
inline jumpring::ParsedItem parse_item(std::string_view text) {
  constexpr std::string_view name = ":JR_ID:";
  std::optional<jumpring::Id> id;
  if (const std::size_t at = text.find(name); at != text.npos) {
    const std::string_view rest = text.substr(at + name.size());
    const std::size_t start = rest.find_first_not_of(' ');
    if (start != rest.npos) {
      id = jumpring::Id::parse(rest.substr(start, jumpring::Id::length));
    }
  }
  if (!id) {
    id = jumpring::Id::parse("A48K7QZ2");
  }
  return jumpring::parse_item(text, *id);
}
