#include "cli/args.hpp"

#include "core/error.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace jumpring {

namespace {

[[noreturn]] void refuse(const std::string& message) {
  throw JrError(message, ExitCode::invalid);
}

// An argument split at its first =: "--due=+3d" is "--due" and "+3d".
struct SplitArg {
  std::string name;
  std::optional<std::string> value;
};

SplitArg split(const std::string& arg) {
  const std::size_t equals = arg.find('=');
  if (equals == std::string::npos) {
    return {.name = arg, .value = {}};
  }
  return {.name = arg.substr(0, equals), .value = arg.substr(equals + 1)};
}

const FlagSpec* find_spec(std::span<const FlagSpec> specs,
                          std::string_view name) {
  const auto found = std::ranges::find(specs, name, &FlagSpec::name);
  return found == specs.end() ? nullptr : &*found;
}

std::string unknown_flag(const std::string& name,
                         std::span<const FlagSpec> specs) {
  std::string known;
  for (const FlagSpec& spec : specs) {
    known += known.empty() ? "known here: " : ", ";
    known += spec.name;
  }
  if (known.empty()) {
    known = "this command has none";
  }
  return "unknown flag " + name + " (" + known +
         "); put -- before text that starts with a dash";
}

} // namespace

bool Args::has(std::string_view name) const {
  return flags.find(name) != flags.end();
}

std::optional<std::string> Args::value(std::string_view name) const {
  const auto found = flags.find(name);
  if (found == flags.end() || found->second.empty()) {
    return std::nullopt;
  }
  return found->second.front();
}

std::vector<std::string> Args::values(std::string_view name) const {
  const auto found = flags.find(name);
  return found == flags.end() ? std::vector<std::string>{} : found->second;
}

Args parse_args(std::span<const std::string> args,
                std::span<const FlagSpec> specs) {
  Args result;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& arg = args[i];
    if (arg == "--") {
      const auto rest = args.subspan(i + 1);
      result.positionals.insert(result.positionals.end(), rest.begin(),
                                rest.end());
      break;
    }
    if (!arg.starts_with('-') || arg == "-") {
      result.positionals.push_back(arg);
      continue;
    }

    auto [name, value] = split(arg);
    const FlagSpec* spec = find_spec(specs, name);
    if (spec == nullptr) {
      refuse(unknown_flag(name, specs));
    }
    if (spec->kind != FlagKind::list && result.has(name)) {
      refuse(name + " is given twice");
    }
    if (spec->kind == FlagKind::toggle) {
      if (value) {
        refuse(name + " takes no value");
      }
      result.flags[name]; // the entry alone means "given"
      continue;
    }

    if (!value) {
      if (i + 1 == args.size()) {
        refuse(name + " needs a value");
      }
      ++i;
      // "-s --note" is more likely a forgotten summary than one that reads
      // "--note". Other text with a dash, like a Markdown list, is fine.
      if (find_spec(specs, split(args[i]).name) != nullptr) {
        std::string message = name;
        message += " needs a value, but ";
        message += args[i];
        message += " is a flag; if you mean that text, write ";
        message += name;
        message += '=';
        message += args[i];
        refuse(message);
      }
      value = args[i];
    }
    result.flags[name].push_back(std::move(*value));
  }
  return result;
}

} // namespace jumpring
