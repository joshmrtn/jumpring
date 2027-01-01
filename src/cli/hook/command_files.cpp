#include "cli/hook/command_files.hpp"

#include "cli/hook/translator.hpp"
#include "cli/run.hpp"
#include "core/org_lines.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

constexpr std::string_view blanks = " \t\r\n";

// What the names of variables are made of.
constexpr std::string_view name_characters =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";

// Takes the longest start of `text` that only has `characters`.
std::string_view take_while(std::string_view& text,
                            std::string_view characters) {
  const std::size_t size =
      std::min(text.find_first_not_of(characters), text.size());
  const std::string_view taken = text.substr(0, size);
  text.remove_prefix(size);
  return taken;
}

// The variable's value, or null. In any case if there's no exact match: to
// PowerShell, $env:temp is TEMP.
const std::string* find_variable(const Environment& variables,
                                 std::string_view name) {
  if (const auto exact = variables.find(name); exact != variables.end()) {
    return &exact->second;
  }
  const auto similar =
      std::ranges::find_if(variables, [name](const auto& variable) {
        return equal_ignoring_case(variable.first, name);
      });
  return similar == variables.end() ? nullptr : &similar->second;
}

// `text` with the values of $NAME and ${NAME}, and PowerShell's $env:NAME and
// ${env:NAME}. Variables that aren't in `variables` stay as they are.
std::string fill_in(std::string_view text, const Environment& variables) {
  // Longer than any path. Without a limit, S=$S$S over and over would take all
  // the memory there is.
  constexpr std::size_t max_size = 32'768;
  std::string result;
  while (!text.empty() && result.size() <= max_size) {
    const std::size_t dollar = std::min(text.find('$'), text.size());
    result += text.substr(0, dollar);
    text.remove_prefix(dollar);
    std::string_view rest = text;
    if (rest.empty()) {
      break;
    }
    rest.remove_prefix(1);
    const bool braces = rest.starts_with('{');
    rest.remove_prefix(braces ? 1 : 0);
    rest.remove_prefix(rest.starts_with("env:") ? 4 : 0);
    const std::string* value =
        find_variable(variables, take_while(rest, name_characters));
    if (value == nullptr || (braces && !rest.starts_with('}'))) {
      result += '$';
      text.remove_prefix(1);
      continue;
    }
    rest.remove_prefix(braces ? 1 : 0);
    result += *value;
    text = rest;
  }
  return result;
}

// Whether a shell takes the blank after this character as a part of the word:
// in Bash after a backslash, in PowerShell after a backtick.
bool escapes_blank(std::string_view text) {
  return text.starts_with("\\ ") || text.starts_with("` ");
}

// The value at the start of `text`, without its quotes. They can be around a
// part of it: "$HOME"/drafts.
std::string value_at(std::string_view text) {
  std::string value;
  while (!text.empty()) {
    const char c = text.front();
    if (c == '"' || c == '\'') {
      const std::size_t end = text.find(c, 1);
      if (end == std::string_view::npos) {
        break;
      }
      value += text.substr(1, end - 1);
      text.remove_prefix(end + 1);
      continue;
    }
    if (escapes_blank(text)) {
      text.remove_prefix(1);
    } else if (std::string_view(" \t\r\n;&|)").find(c) !=
               std::string_view::npos) {
      break;
    }
    value += text.front();
    text.remove_prefix(1);
  }
  return value;
}

// The variables at each point of the command where one gets another value:
// F=a; cat $F; F=b; cat $F needs both. Sets what the command does, as in
// NAME=value, or $NAME = value in PowerShell. The last one has all of them.
std::vector<Environment> find_variables(std::string_view command,
                                        const Environment& env) {
  // More than a command needs. Each is a copy of the whole environment.
  constexpr std::size_t max_states = 50;
  std::vector<Environment> states{env};
  while (!command.empty()) {
    const std::string_view name = take_while(command, name_characters);
    if (name.empty()) {
      command.remove_prefix(1);
      continue;
    }
    std::string_view rest = command;
    take_while(rest, blanks);
    if (!rest.starts_with('=')) {
      continue;
    }
    rest.remove_prefix(1);
    take_while(rest, blanks);
    std::string value = fill_in(value_at(rest), states.back());
    const std::string* old_value = find_variable(states.back(), name);
    if (old_value != nullptr && *old_value != value &&
        states.size() < max_states) {
      states.push_back(states.back());
    }
    states.back().insert_or_assign(std::string(name), std::move(value));
  }
  return states;
}

// Adds the parts of `text` between any of `separators`, except empty ones.
void add_parts(std::string_view text, std::string_view separators,
               std::vector<std::string>& parts) {
  while (!text.empty()) {
    const std::size_t end =
        std::min(text.find_first_of(separators), text.size());
    if (end > 0) {
      parts.emplace_back(text.substr(0, end));
    }
    text.remove_prefix(std::min(end + 1, text.size()));
  }
}

// Adds `word`, and what's after each of its first few =, @ and commas:
// --body-file=x, body=@x. Only a few, since a long line of = would take
// forever.
void add_word(std::string_view word, std::vector<std::string>& words) {
  constexpr int max_starts = 5;
  for (int i = 0; i < max_starts && !word.empty(); ++i) {
    words.emplace_back(word);
    const std::size_t separator = word.find_first_of("=@,");
    if (separator == std::string_view::npos) {
      break;
    }
    word.remove_prefix(separator + 1);
  }
}

void remove_repeated(std::vector<std::string>& texts) {
  std::ranges::sort(texts);
  const auto repeated = std::ranges::unique(texts);
  texts.erase(repeated.begin(), repeated.end());
}

// Everything in the command that could be a path, each once. Most of it isn't
// one.
std::vector<std::string> find_words(std::string_view command) {
  constexpr std::string_view separators = " \t\r\n;&|()<>`";
  // Stands for an escaped blank until the command is split.
  constexpr char kept_blank = '\x1f';
  // Without the quotes, since they can be around a part of a path: "$S"/x.
  std::string unquoted;
  std::string with_blanks;
  for (std::size_t i = 0; i < command.size(); ++i) {
    if (command[i] == '"' || command[i] == '\'') {
      continue;
    }
    unquoted += command[i];
    if (escapes_blank(command.substr(i))) {
      with_blanks += kept_blank;
      unquoted += command[++i];
    } else {
      with_blanks += command[i];
    }
  }
  std::vector<std::string> parts;
  add_parts(unquoted, separators, parts);
  add_parts(unquoted, " \t\r\n;&|()<>`=@,", parts); // the first of a.md,b.md
  add_parts(with_blanks, separators, parts);
  // And what's between quotes, since a path in them can have blanks.
  add_parts(command, "\"", parts);
  add_parts(command, "'", parts);

  // No path is longer, but the whole command can be one of the parts.
  constexpr std::size_t max_part = 4096;
  std::erase_if(parts,
                [](const std::string& part) { return part.size() > max_part; });
  std::vector<std::string> words;
  for (std::string& part : parts) {
    std::ranges::replace(part, kept_blank, ' ');
    add_word(part, words);
    // The end of a block in PowerShell, {cat x}, but not of ${NAME}.
    if (part.ends_with('}') &&
        std::ranges::count(part, '}') > std::ranges::count(part, '{')) {
      part.pop_back();
      add_word(part, words);
    }
  }
  remove_repeated(words);
  return words;
}

// Where the file that a shell calls `word` can be for jr. ~ is the home
// directory, and Git Bash on Windows has names of its own: /c/Users for
// C:/Users, and /tmp for the user's directory for temporary files. All of them,
// since jr doesn't know which shell it is: to others, /tmp is C:/tmp.
std::vector<std::filesystem::path> resolve(const Invocation& there,
                                           std::string_view word) {
  if ((word.starts_with("~/") || word.starts_with("~\\")) &&
      !there.home.empty()) {
    return {there.home / utf8_path(std::string(word.substr(2)))};
  }
  std::vector<std::filesystem::path> paths{there.cwd /
                                           utf8_path(std::string(word))};
  constexpr std::string_view tmp = "/tmp/";
  const auto temp = there.env.find("TEMP");
  if (word.starts_with(tmp) && temp != there.env.end()) {
    paths.push_back(there.cwd / utf8_path(temp->second) /
                    utf8_path(std::string(word.substr(tmp.size()))));
  }
  constexpr std::string_view letters =
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  if (word.size() > 3 && word[0] == '/' && word[2] == '/' &&
      letters.find(word[1]) != std::string_view::npos) {
    paths.push_back(there.cwd / utf8_path(std::string(1, word[1]) + ":" +
                                          std::string(word.substr(2))));
  }
  return paths;
}

} // namespace

std::vector<CommandFile> find_command_files(const Invocation& there,
                                            std::string_view command) {
  Environment env = there.env;
  if (!there.home.empty()) {
    // PowerShell's $HOME, which needn't be in the environment.
    const std::u8string home = there.home.u8string();
    env.emplace("HOME", std::string(home.begin(), home.end()));
  }
  const std::vector<Environment> states = find_variables(command, env);
  std::vector<std::string> names;
  for (const std::string& word : find_words(command)) {
    if (word.find('$') == std::string::npos) {
      names.push_back(word);
      continue;
    }
    for (const Environment& variables : states) {
      names.push_back(fill_in(word, variables));
    }
  }
  remove_repeated(names);

  std::vector<CommandFile> files;
  for (const std::string& name : names) {
    for (std::filesystem::path& path : resolve(there, name)) {
      // Also false for what can't be a path at all, such as most of the
      // command.
      std::error_code error;
      if (std::filesystem::is_regular_file(path, error)) {
        files.push_back({.name = name, .path = std::move(path)});
      }
    }
  }
  return files;
}

} // namespace jumpring
