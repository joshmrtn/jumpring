#include "store/index.hpp"

#include "core/file_path.hpp"
#include "core/id.hpp"
#include "core/org_lines.hpp"
#include "core/timestamp.hpp"
#include "platform/platform.hpp"
#include "store/fs.hpp"
#include "store/layout.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <system_error>
#include <utility>

namespace jumpring {

namespace {

// Raise the number with every change to the format, and with every change to
// parse_item() that makes it read a file differently: the entries of files that
// haven't changed would keep the old values.
constexpr std::string_view header = "jumpring index 3\n";

// In the order of the enums.
constexpr std::array<std::string_view, 4> status_names{"none", "todo", "done",
                                                       "dropped"};
constexpr std::array<std::string_view, 2> kind_names{"todo", "note"};

// Adds one line to `out`, field by field.
class LineWriter {
public:
  explicit LineWriter(std::string& out) : out_(out) {}

  // Tabs and newlines separate fields and lines, so in a value they become \t
  // and \n, and a backslash becomes two.
  void field(std::string_view value) {
    if (!first_) {
      out_ += '\t';
    }
    first_ = false;
    for (const char c : value) {
      switch (c) {
      case '\t':
        out_ += "\\t";
        break;
      case '\n':
        out_ += "\\n";
        break;
      case '\\':
        out_ += "\\\\";
        break;
      default:
        out_ += c;
      }
    }
  }

  void field(const std::optional<Timestamp>& time) {
    field(time ? time->text() : "");
  }

  // The entries, separated by spaces.
  template <typename Entry, typename ToText>
  void list(const std::vector<Entry>& entries, ToText to_text) {
    std::string text;
    for (const Entry& entry : entries) {
      text += text.empty() ? "" : " ";
      text += to_text(entry);
    }
    field(text);
  }

private:
  std::string& out_;
  bool first_ = true;
};

void write_entry(const IndexEntry& entry, std::string& out) {
  const Item& item = entry.item;
  LineWriter line(out);
  line.field(item.id.text());
  line.field(std::to_string(entry.mtime));
  line.field(std::to_string(entry.size));
  line.field(std::to_string(entry.hash));
  line.field(status_names.at(static_cast<std::size_t>(item.status)));
  line.field(kind_names.at(static_cast<std::size_t>(item.kind)));
  line.field(item.priority ? std::to_string(*item.priority) : "");
  line.field(item.created);
  line.field(item.scheduled);
  line.field(item.deadline);
  line.field(item.closed);
  line.field(item.last_repeat);
  line.field(item.author.value_or(""));
  line.list(item.needs, [](const Id& id) { return id.text(); });
  line.list(item.projects, quote);
  line.list(item.files, [](const FilePath& file) { return file.text(); });
  line.field(item.title);
  line.field(item.summary.value_or(""));
  out += '\n';
}

// Reads the fields of one line, in the order they were written. After the
// first one that's missing or can't be read, complete() is false.
class LineReader {
public:
  // `line` is without its newline.
  explicit LineReader(std::string_view line) : rest_(line) {}

  // Whether every field could be read, and none are left.
  [[nodiscard]] bool complete() const { return ok_ && !rest_; }

  // The field as it is in the file. Enough for values that never contain a
  // tab, newline or backslash.
  std::string_view raw() {
    if (!rest_) {
      ok_ = false;
      return "";
    }
    const std::string_view line = *rest_;
    const std::size_t tab = line.find('\t');
    if (tab == line.npos) {
      rest_.reset();
    } else {
      rest_ = line.substr(tab + 1);
    }
    return line.substr(0, tab);
  }

  std::string text() {
    std::string_view field = raw();
    std::string result;
    result.reserve(field.size());
    while (!field.empty()) {
      const std::size_t plain = std::min(field.find('\\'), field.size());
      result += field.substr(0, plain);
      field.remove_prefix(plain);
      if (field.empty()) {
        break;
      }
      const char escaped = field.size() > 1 ? field[1] : ' ';
      if (escaped != 't' && escaped != 'n' && escaped != '\\') {
        ok_ = false;
        break;
      }
      result += escaped == 't' ? '\t' : escaped == 'n' ? '\n' : '\\';
      field.remove_prefix(2);
    }
    return result;
  }

  std::optional<std::string> optional_text() {
    std::string result = text();
    return result.empty() ? std::nullopt : std::optional(std::move(result));
  }

  template <typename Number> Number number() {
    return to_number<Number>(raw());
  }

  std::optional<int> priority() {
    const std::string_view field = raw();
    if (field.empty()) {
      return std::nullopt;
    }
    const int result = to_number<int>(field);
    ok_ = ok_ && result >= 1 && result <= 3;
    return result;
  }

  // `names` has the name of every value, in the order of the enum.
  template <typename Enum, std::size_t Count>
  Enum name(const std::array<std::string_view, Count>& names) {
    const auto it = std::ranges::find(names, raw());
    if (it == names.end()) {
      ok_ = false;
      return {};
    }
    return static_cast<Enum>(it - names.begin());
  }

  std::optional<Timestamp> time() {
    const std::string_view field = raw();
    return field.empty() ? std::nullopt : checked(Timestamp::parse(field));
  }

  // The entries of a list. `take` removes the first one from the text and
  // returns it, and `parse` reads it, or returns nothing if it can't.
  template <typename Entry, typename Take, typename Parse>
  std::vector<Entry> list(Take take, Parse parse) {
    const std::string field = text();
    std::string_view left = field;
    std::vector<Entry> result;
    while (!left.empty()) {
      if (const auto entry = checked(parse(take(left)))) {
        result.emplace_back(*entry);
      }
    }
    return result;
  }

private:
  // Notes it if there is no value.
  template <typename Value>
  std::optional<Value> checked(std::optional<Value> value) {
    ok_ = ok_ && value;
    return value;
  }

  template <typename Number> Number to_number(std::string_view field) {
    Number result = 0;
    const char* const begin = field.data();
    const char* const end = begin + field.size();
    const auto [stop, error] = std::from_chars(begin, end, result);
    ok_ = ok_ && error == std::errc() && stop == end;
    return result;
  }

  std::optional<std::string_view> rest_; // empty after the last field
  bool ok_ = true;
};

std::optional<IndexEntry> parse_entry(std::string_view text) {
  LineReader line(text);
  const std::optional<Id> id = Id::parse(line.raw());
  if (!id) {
    return std::nullopt;
  }
  IndexEntry entry{.item = {.id = *id}};
  Item& item = entry.item;
  entry.mtime = line.number<std::int64_t>();
  entry.size = line.number<std::uint64_t>();
  entry.hash = line.number<std::uint64_t>();
  item.status = line.name<Status>(status_names);
  item.kind = line.name<Kind>(kind_names);
  item.priority = line.priority();
  item.created = line.time();
  item.scheduled = line.time();
  item.deadline = line.time();
  item.closed = line.time();
  item.last_repeat = line.time();
  item.author = line.optional_text();
  item.needs = line.list<Id>(take_word, Id::parse);
  item.projects = line.list<std::string>(take_entry, unquote);
  item.files = line.list<FilePath>(take_entry, FilePath::parse);
  item.title = line.text();
  item.summary = line.optional_text();
  return line.complete() ? std::optional(std::move(entry)) : std::nullopt;
}

} // namespace

std::string write_index(std::span<const IndexEntry> entries) {
  std::string result(header);
  for (const IndexEntry& entry : entries) {
    write_entry(entry, result);
  }
  return result;
}

std::optional<std::vector<IndexEntry>> parse_index(std::string_view text) {
  if (!text.starts_with(header)) {
    return std::nullopt;
  }
  text.remove_prefix(header.size());

  std::vector<IndexEntry> entries;
  while (!text.empty()) {
    const std::size_t newline = text.find('\n');
    if (newline == text.npos) {
      return std::nullopt; // the last line was cut off
    }
    std::optional<IndexEntry> entry = parse_entry(text.substr(0, newline));
    if (!entry ||
        (!entries.empty() && entry->item.id <= entries.back().item.id)) {
      return std::nullopt;
    }
    entries.push_back(std::move(*entry));
    text.remove_prefix(newline + 1);
  }
  return entries;
}

std::vector<IndexEntry> load_index(const StoreLayout& store) {
  try {
    return parse_index(read_file(store.index))
        .value_or(std::vector<IndexEntry>());
  } catch (const std::system_error&) {
    return {}; // missing, as in a new store, or it can't be read
  }
}

void save_index(const StoreLayout& store, std::span<const IndexEntry> entries) {
  const std::string text = write_index(entries);
  try {
    atomic_write(store.index, text, store.cache);
  } catch (const std::system_error&) {
    return; // the old index still works: entries of changed files don't match
  }
}

} // namespace jumpring
