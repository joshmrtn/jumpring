#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace jumpring {

// One entry of :FILES:, a file or directory.
struct FilePath {
  enum class Kind {
    repo_relative, // src/auth/: in the item's only project
    project,       // infra:auth/: in the named project
    home,          // ~/.config/git/
  };

  Kind kind = Kind::repo_relative;
  std::string project = {}; // only for Kind::project
  std::string path;         // without "infra:" or "~/"; empty for ~ itself

  // Reads src/auth/, infra:auth/ or ~/.config/git/, or any of these in quotes.
  static std::optional<FilePath> parse(std::string_view entry);

  // The entry for :FILES:, in quotes if it needs them.
  [[nodiscard]] std::string text() const;

  friend bool operator==(const FilePath&, const FilePath&) = default;
};

// Removes the first entry of :FILES: or :PROJECT: from `text` and returns it,
// quotes included. An entry that starts with a quote may contain spaces;
// without a closing quote it's all the rest.
std::string_view take_entry(std::string_view& text);

// The entry without the quotes around it. Nothing if it's empty or has a
// quote anywhere else.
std::optional<std::string_view> unquote(std::string_view entry);

// `text` as an entry: in quotes if it contains blanks. It can't contain a
// quote itself; there is no way to write that.
std::string quote(std::string_view text);

} // namespace jumpring
