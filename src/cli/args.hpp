#pragma once

#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace jumpring {

enum class FlagKind {
  toggle, // --note: there or not
  value,  // -s TEXT: at most once
  list,   // --file PATH: any number of times
};

// One flag a command takes. The name includes its dashes: "-s", "--file".
struct FlagSpec {
  std::string_view name;
  FlagKind kind;
};

// A command's arguments, sorted into flags and the rest.
struct Args {
  std::vector<std::string> positionals;
  // Only the flags that were given. A toggle has no values.
  std::map<std::string, std::vector<std::string>, std::less<>> flags;

  [[nodiscard]] bool has(std::string_view name) const;

  // The flag's value, or nothing if it wasn't given.
  [[nodiscard]] std::optional<std::string> value(std::string_view name) const;

  // All values of a list flag, in order; empty if it wasn't given.
  [[nodiscard]] std::vector<std::string> values(std::string_view name) const;
};

// Reads what comes after the command's name. Flags and positionals can be in
// any order. A value is the next argument (-p 1) or follows a = (-p=1). After
// "--" everything is a positional; "-" alone is one too (it means stdin).
// Throws JrError if the arguments don't fit `specs`.
Args parse_args(std::span<const std::string> args,
                std::span<const FlagSpec> specs);

} // namespace jumpring
