#include "core/table.hpp"

#include "core/utf8.hpp"

#include <algorithm>
#include <string_view>

namespace jumpring {
namespace {

bool is_control(char c) {
  const auto byte = static_cast<unsigned char>(c);
  return byte < 0x20 || byte == 0x7F;
}

std::string write_cell(std::string_view cell) {
  if (cell.empty()) {
    return "-";
  }
  std::string text = replace_invalid_utf8(cell);
  std::ranges::replace_if(text, is_control, ' ');
  return text;
}

} // namespace

std::string write_table(const Table& table) {
  std::string text =
      table.name + '[' + std::to_string(table.rows.size()) + "]{";
  std::string_view separator;
  for (const std::string& field : table.fields) {
    text += separator;
    text += field;
    separator = "\t";
  }
  text += "}:\n";
  for (const std::vector<std::string>& row : table.rows) {
    separator = "  ";
    for (const std::string& cell : row) {
      text += separator;
      text += write_cell(cell);
      separator = "\t";
    }
    text += '\n';
  }
  return text;
}

} // namespace jumpring
