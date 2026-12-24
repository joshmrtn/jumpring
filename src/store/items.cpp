#include "store/items.hpp"

#include "core/id.hpp"
#include "core/item.hpp"
#include "core/org.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

constexpr std::string_view extension = ".org";

// `id` is the ID in the name, if there is one in lower case.
Finding bad_file_name(const std::string& name, const std::optional<Id>& id) {
  return {.severity = Severity::error,
          .key = "bad-file-name " + name,
          .item = id,
          .message = "the file name " + name + " isn't an ID in upper case",
          .fix = id ? "rename it to " + std::string(id->text()) +
                          std::string(extension)
                    : "rename it to the JR_ID in the file, or delete it if "
                      "it's a copy"};
}

Finding cant_read_file(const Id& id, const std::system_error& error) {
  return {.severity = Severity::error,
          .key = "cant-read-file " + std::string(id.text()),
          .item = id,
          .message = error.what(),
          .fix = "check the file's permissions, and that no other program has "
                 "it locked"};
}

} // namespace

LoadedItems load_items(const std::filesystem::path& dir) {
  std::vector<DirEntry> entries = list_dir(dir);
  std::ranges::sort(entries, {}, &DirEntry::name);

  std::vector<Item> items;
  std::vector<Id> unreadable;
  std::vector<Finding> findings;
  for (const DirEntry& entry : entries) {
    std::string_view stem = entry.name;
    if (stem.starts_with('.') || !stem.ends_with(extension)) {
      continue;
    }
    stem.remove_suffix(extension.size());

    const std::optional<Id> id = Id::parse(stem);
    if (!id || id->text() != stem) {
      findings.push_back(bad_file_name(entry.name, id));
      if (id) {
        unreadable.push_back(*id);
      }
      continue;
    }

    std::string text;
    try {
      text = read_file(dir / entry.name);
    } catch (const std::system_error& error) {
      if (error.code() != std::errc::no_such_file_or_directory) {
        findings.push_back(cant_read_file(*id, error));
        unreadable.push_back(*id);
      } // else it was deleted after list_dir() saw it
      continue;
    }

    ParsedItem parsed = parse_item(text, *id);
    if (parsed.item) {
      items.push_back(std::move(*parsed.item));
    } else {
      unreadable.push_back(*id);
    }
    std::ranges::move(parsed.findings, std::back_inserter(findings));
  }
  return {.snapshot = Snapshot(std::move(items), std::move(unreadable)),
          .findings = std::move(findings)};
}

} // namespace jumpring
