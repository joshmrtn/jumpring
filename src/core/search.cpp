#include "core/search.hpp"

#include "core/org_lines.hpp"

#include <algorithm>

namespace jumpring {

namespace {

// `text` in lower case (ASCII only), with one space for each run of blanks, and
// none at the start or end.
std::string simplified(std::string_view text) {
  std::string result;
  result.reserve(text.size());
  for (std::string_view word = take_word(text); !word.empty();
       word = take_word(text)) {
    if (!result.empty()) {
      result += ' ';
    }
    for (const char c : word) {
      result += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
  }
  return result;
}

} // namespace

Search::Search(const std::vector<std::string>& terms) {
  for (const std::string& term : terms) {
    terms_.push_back(simplified(term));
  }
}

bool Search::matches(const Item& item) const {
  // One line for each field. A term has no newline, so none is found across
  // two fields.
  std::string text = simplified(item.title);
  const auto add = [&](std::string_view field) {
    text += '\n';
    text += simplified(field);
  };
  add(item.summary.value_or(""));
  add(item.description);
  for (const Comment& comment : item.comments) {
    add(comment.body);
  }
  return std::ranges::all_of(terms_, [&](const std::string& term) {
    return text.find(term) != text.npos;
  });
}

} // namespace jumpring
