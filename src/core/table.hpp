#pragma once

#include <string>
#include <vector>

namespace jumpring {

// A list of things with the same fields, for people and agents to read.
struct Table {
  std::string name; // what the rows are: "items"
  std::vector<std::string> fields;
  // Each row has one cell per field, in the same order. An empty cell means
  // that there's no value.
  std::vector<std::vector<std::string>> rows = {};
};

// The table as text: a header with the number of rows and the fields, then a
// line per row, with tabs between the cells.
//
//   items[2]{id	title}:
//     A48	Fix the login page
//     B7Q	-
//
// It looks like TOON, but nothing is quoted or escaped, so it isn't meant to be
// parsed. A cell without a value is "-". Control characters, such as a tab or a
// newline, become spaces, and invalid UTF-8 becomes U+FFFD, so a row is always
// one line with the right number of cells.
std::string write_table(const Table& table);

} // namespace jumpring
