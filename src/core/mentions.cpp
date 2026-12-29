#include "core/mentions.hpp"

#include "core/id.hpp"
#include "core/org_lines.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string>

namespace jumpring {

namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_word_character(char c) {
  return is_digit(c) || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
         c == '_';
}

// Whether an ID can start with `text`.
bool is_handle(std::string_view text) {
  if (text.size() < Id::min_handle_length || text.size() > Id::length ||
      starts_like_color(text)) {
    return false;
  }
  const std::string rest(Id::length - text.size(), '0');
  return Id::parse(std::string(text) + rest).has_value();
}

// Whether text[position] is the first byte of an accented, Greek, Cyrillic or
// similar letter. In UTF-8, those are the characters with 2 bytes, from C3 on.
// Quotes and dashes have 3, or 2 starting with C2.
bool is_other_letter(std::string_view text, std::size_t position) {
  if (position >= text.size()) {
    return false;
  }
  const auto byte = static_cast<unsigned char>(text[position]);
  return byte >= 0xC3 && byte <= 0xDF;
}

// The word that starts right after `position`.
std::string_view word_after(std::string_view text, std::size_t position) {
  const std::string_view rest = text.substr(position + 1);
  const auto end = std::ranges::find_if_not(rest, is_word_character);
  return rest.substr(0, static_cast<std::size_t>(end - rest.begin()));
}

// Below, a block of code starts and ends with a line that has one of these
// after #+begin_ or #+end_. Returns the name, or nothing for another line.
std::optional<std::string_view> code_block_name(std::string_view line,
                                                std::string_view start) {
  const std::string_view word = take_word(line);
  if (!equal_ignoring_case(word.substr(0, start.size()), start)) {
    return std::nullopt;
  }
  const std::string_view name = word.substr(start.size());
  for (const std::string_view code : {"src", "example", "export"}) {
    if (equal_ignoring_case(name, code)) {
      return code;
    }
  }
  return std::nullopt;
}

// If a code block starts at line `begin`, the index of its last line. Nothing
// if it has no end line before the next heading.
std::optional<std::size_t>
find_block_end(const std::vector<std::string_view>& lines, std::size_t begin) {
  const auto name = code_block_name(lines[begin], "#+begin_");
  if (!name) {
    return std::nullopt;
  }
  for (std::size_t i = begin + 1; i < lines.size(); ++i) {
    if (heading_level(lines[i]) > 0) {
      break;
    }
    std::string_view rest = lines[i];
    take_word(rest);
    if (code_block_name(lines[i], "#+end_") == name && trim(rest).empty()) {
      return i;
    }
  }
  return std::nullopt;
}

// A line like ": text", which org shows as it is.
bool is_fixed_width(std::string_view line) { return take_word(line) == ":"; }

// "- ", "+ ", "1. " or "1) ", or an indented "* ".
bool is_list_item(std::string_view line) {
  std::string_view bullet = take_word(line);
  if (bullet == "-" || bullet == "+" || bullet == "*") {
    return true;
  }
  if (!bullet.ends_with('.') && !bullet.ends_with(')')) {
    return false;
  }
  bullet.remove_suffix(1);
  return !bullet.empty() && std::ranges::all_of(bullet, is_digit);
}

// Whether the line is a paragraph's text, or nothing but a line of its own: a
// heading, a table row, a comment, or the start of a block or a drawer.
bool is_paragraph_line(std::string_view line) {
  std::string_view rest = line;
  const std::string_view word = take_word(rest);
  const bool drawer = word.size() > 2 && word.starts_with(':') &&
                      word.ends_with(':') && trim(rest).empty();
  return !word.empty() && heading_level(line) == 0 && word != "#" &&
         !word.starts_with("#+") && !word.starts_with('|') && !drawer;
}

// Whether `c` can be next to =code=. At the start or end of a line, nothing
// needs to be. The * / _ + aren't in org's lists, but *=code=* is code there
// too.
bool can_be_before_code(char c) {
  return std::string_view(" \t\r\n-('\"{*/_+").find(c) !=
         std::string_view::npos;
}
bool can_be_after_code(char c) {
  return std::string_view(" \t\r\n-.,;:!?'\")}\\[*/_+").find(c) !=
         std::string_view::npos;
}

bool is_blank(char c) { return blanks.find(c) != blanks.npos; }

// If inline code starts at `begin`, the position of the = or ~ that ends it.
std::optional<std::size_t> find_code_end(std::string_view text,
                                         std::size_t begin) {
  const char mark = text[begin];
  if ((mark != '=' && mark != '~') ||
      (begin > 0 && !can_be_before_code(text[begin - 1])) ||
      begin + 1 == text.size() || is_blank(text[begin + 1])) {
    return std::nullopt;
  }
  for (std::size_t i = begin + 2; i < text.size(); ++i) {
    if (text[i] == mark && !is_blank(text[i - 1]) &&
        (i + 1 == text.size() || can_be_after_code(text[i + 1]))) {
      return i;
    }
  }
  return std::nullopt;
}

// The part of a text from `begin` to `end`.
struct Range {
  std::size_t begin = 0;
  std::size_t end = 0;
};

// If a link starts at `begin`, the range of its text in [[target][text]]. For
// [[target]], an empty one at its end.
std::optional<Range> find_link_text(std::string_view text, std::size_t begin) {
  if (!text.substr(begin).starts_with("[[")) {
    return std::nullopt;
  }
  std::size_t i = begin + 2;
  while (i < text.size() && text[i] != '[' && text[i] != ']') {
    i += text[i] == '\\' ? 2 : 1; // the target can have \] in it
  }
  const std::string_view rest = text.substr(std::min(i, text.size()));
  if (rest.starts_with("]]")) {
    return Range{.begin = i, .end = i};
  }
  const std::size_t end = text.find("]]", i);
  if (!rest.starts_with("][") || end == text.npos) {
    return std::nullopt;
  }
  return Range{.begin = i + 2, .end = end};
}

// If "://" is at `begin`, where the web address around it ends.
std::optional<std::size_t> find_address_end(std::string_view text,
                                            std::size_t begin) {
  if (!text.substr(begin).starts_with("://")) {
    return std::nullopt;
  }
  return std::min(text.find_first_of(" \t\r\n<>[]", begin), text.size());
}

// Whether a word starts at `position`: nothing is right before it but opening
// brackets, quotes and org's * for bold, as in (#A4K). Not in url(#A4K).
bool starts_word(std::string_view text, std::size_t position) {
  constexpr std::array<std::string_view, 8> openers = {
      "(", "[", "{", "\"", "'", "*", "\u201c", "\u2018"};
  std::string_view before = text.substr(0, position);
  while (true) {
    const auto opener = std::ranges::find_if(
        openers, [&](std::string_view o) { return before.ends_with(o); });
    if (opener == openers.end()) {
      break;
    }
    before.remove_suffix(opener->size());
  }
  return before.empty() ||
         std::string_view(" \t\r\n").find(before.back()) != before.npos;
}

bool is_mention(std::string_view text, std::size_t position,
                std::string_view word) {
  return is_handle(word) &&
         !is_other_letter(text, position + 1 + word.size()) &&
         starts_word(text, position);
}

// Adds the mentions in a part of `text`: a paragraph, a table cell, a link's
// text or a line of its own. Inline code never goes past such a part.
void add_mentions(std::string_view text, Range range,
                  std::vector<Mention>& mentions) {
  const std::string_view part =
      text.substr(range.begin, range.end - range.begin);
  std::size_t i = 0;
  while (i < part.size()) {
    if (const auto code_end = find_code_end(part, i)) {
      i = *code_end + 1;
    } else if (const auto link = find_link_text(part, i)) {
      add_mentions(
          text,
          {.begin = range.begin + link->begin, .end = range.begin + link->end},
          mentions);
      i = link->end + 2; // after the ]]
    } else if (const auto address_end = find_address_end(part, i)) {
      i = *address_end;
    } else {
      if (part[i] == '#') {
        const std::string_view word = word_after(part, i);
        if (is_mention(part, i, word)) {
          mentions.push_back({.position = range.begin + i, .handle = word});
        }
      }
      ++i;
    }
  }
}

// Adds the mentions in each cell of a table row.
void add_row_mentions(std::string_view text, Range row,
                      std::vector<Mention>& mentions) {
  while (row.begin < row.end) {
    const std::size_t bar = std::min(text.find('|', row.begin), row.end);
    add_mentions(text, {.begin = row.begin, .end = bar}, mentions);
    row.begin = bar + 1;
  }
}

// 1 if `text` starts with a #, else 0.
std::size_t hash_length(std::string_view text) {
  return text.starts_with('#') ? 1 : 0;
}

// The leak that starts right at `position`, with its #, or an empty text.
std::string_view leak_at(std::string_view text, std::size_t position,
                         const PrefixTable& ids) {
  const std::string_view rest = text.substr(position);
  const std::size_t hash = hash_length(rest);
  const std::string_view full = rest.substr(hash, Id::length);
  // Most text fails parse(), which is much faster than looking it up.
  if (Id::parse(full) && !ids.resolve(full).empty()) {
    return rest.substr(0, hash + Id::length);
  }
  if (hash == 0) {
    return {};
  }
  std::string_view handle = word_after(text, position);
  handle = handle.substr(0, handle.find('_')); // a word can have one
  if (!is_handle(handle) || ids.resolve(handle).empty()) {
    return {};
  }
  return rest.substr(0, hash + handle.size());
}

} // namespace

std::vector<Mention> find_mentions(std::string_view text) {
  const std::vector<std::string_view> lines = split_lines(text);
  std::vector<Mention> mentions;
  // Inline code can't go past its paragraph, so each one is searched by itself:
  // the text from `begin` to `end`, which is where the next line starts.
  std::size_t begin = 0;
  std::size_t end = 0;
  const auto finish_paragraph = [&] {
    add_mentions(text, {.begin = begin, .end = end}, mentions);
    begin = end;
  };
  for (std::size_t i = 0; i < lines.size(); ++i) {
    const std::string_view line = lines[i];
    const std::optional<std::size_t> block_end = find_block_end(lines, i);
    if (block_end || is_fixed_width(line)) {
      finish_paragraph();
      for (const std::size_t last = block_end.value_or(i); i < last; ++i) {
        end += lines[i].size();
      }
      end += lines[i].size();
      begin = end; // skips the code
      continue;
    }
    const bool in_paragraph = is_paragraph_line(line);
    if (!in_paragraph || is_list_item(line)) {
      finish_paragraph();
    }
    end += line.size();
    if (trim_left(line).starts_with('|')) {
      add_row_mentions(text, {.begin = begin, .end = end}, mentions);
      begin = end;
    } else if (!in_paragraph) {
      finish_paragraph();
    }
  }
  finish_paragraph();
  return mentions;
}

ExpandedMentions expand_mentions(std::string_view text,
                                 const PrefixTable& ids) {
  ExpandedMentions result;
  std::size_t copied = 0; // how much of `text` is in the result
  for (const Mention& mention : find_mentions(text)) {
    const std::span<const Id> matches = ids.resolve(mention.handle);
    if (matches.size() != 1) {
      result.unresolved.push_back(mention);
      continue;
    }
    if (mention.handle.size() < Id::length) {
      result.expanded.push_back(mention);
    }
    const std::size_t begin = mention.position + 1; // after the #
    result.text += text.substr(copied, begin - copied);
    result.text += matches.front().text();
    copied = begin + mention.handle.size();
  }
  result.text += text.substr(copied);
  return result;
}

std::vector<Leak> find_leaks(std::string_view text, const PrefixTable& ids) {
  std::vector<Leak> leaks;
  std::size_t i = 0;
  while (i < text.size()) {
    const std::string_view leak = leak_at(text, i, ids);
    if (leak.empty()) {
      ++i;
      continue;
    }
    leaks.push_back({.position = i,
                     .text = leak,
                     .items = ids.resolve(leak.substr(hash_length(leak)))});
    i += leak.size();
  }
  return leaks;
}

} // namespace jumpring
