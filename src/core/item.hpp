#pragma once

#include "core/id.hpp"
#include "core/timestamp.hpp"

#include <optional>
#include <string>
#include <vector>

namespace jumpring {

// The heading keyword.
enum class Status { none, todo, done, dropped };

enum class Kind { todo, note };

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

  friend bool operator==(const FilePath&, const FilePath&) = default;
};

struct Comment {
  Timestamp time;
  std::optional<std::string> author = {};
  std::string body = {}; // raw text, line endings included
};

struct Property {
  std::string name;
  std::string value;

  friend bool operator==(const Property&, const Property&) = default;
};

// One item file.
struct Item {
  Id id;
  std::string title = {};
  Status status = Status::none;
  Kind kind = Kind::note;
  std::optional<int> priority = {};   // 1 to 3, for [#A] to [#C]
  std::vector<std::string> tags = {}; // without the colons
  std::optional<Timestamp> scheduled = {};
  std::optional<Timestamp> deadline = {};
  std::optional<Timestamp> closed = {};
  std::optional<Timestamp> created = {};
  std::optional<Timestamp> last_repeat = {};
  std::optional<std::string> author = {};
  std::optional<std::string> summary = {};
  std::vector<Id> needs = {};
  std::vector<std::string> projects = {};
  std::vector<FilePath> files = {};
  // Properties jr doesn't know, and repeats of ones it does, in file order.
  std::vector<Property> other_properties = {};
  // Raw text of the log entries, line endings included: the lines inside
  // :LOGBOOK:, and entries that org wrote right below the properties.
  std::string logbook = {};
  // Raw text, line endings included. Holds the user's own subheadings.
  std::string description = {};
  std::vector<Comment> comments = {};
};

} // namespace jumpring
