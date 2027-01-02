#include "store/items.hpp"

#include "core/error.hpp"
#include "core/finding.hpp"
#include "core/hash.hpp"
#include "core/id.hpp"
#include "core/item.hpp"
#include "core/org.hpp"
#include "core/org_layout.hpp"
#include "core/org_lines.hpp"
#include "platform/platform.hpp"
#include "store/fs.hpp"
#include "store/index.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <future>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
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

std::string file_name(const Id& id) {
  return std::string(id.text()) + std::string(extension);
}

std::filesystem::path item_path(const StoreLayout& store, const Id& id) {
  return store.items / file_name(id);
}

JrError cant_save(const Id& id, const std::string& reason) {
  return {"can't save " + std::string(id.text()) + ": " + reason,
          ExitCode::invalid};
}

JrError changed_meanwhile(const Id& id) {
  return {"the file of " + std::string(id.text()) +
              " was changed by another program just now; try again",
          ExitCode::busy};
}

// Whether `saved` is `text`, apart from what writing it to a file may change:
// line endings, a missing newline at the end and, for log entries, extra blanks
// at the start of a line, since they're indented like the drawer they go in.
bool same_text(std::string_view text, std::string_view saved,
               bool may_be_indented = false) {
  return std::ranges::equal(
      split_lines(text), split_lines(saved),
      [&](std::string_view line, std::string_view saved_line) {
        for (std::string_view* end : {&line, &saved_line}) {
          if (end->ends_with('\n')) {
            end->remove_suffix(end->ends_with("\r\n") ? 2 : 1);
          }
        }
        if (may_be_indented && saved_line.ends_with(line)) {
          saved_line.remove_suffix(line.size());
          return trim(saved_line).empty();
        }
        return line == saved_line;
      });
}

// Whether `saved`, read back from the new text, is the item that was meant.
bool same_item(const Item& item, Item saved) {
  if (!same_text(item.description, saved.description) ||
      !same_text(item.logbook, saved.logbook, true) ||
      !std::ranges::equal(item.comments, saved.comments,
                          [](const Comment& a, const Comment& b) {
                            return same_text(a.body, b.body);
                          })) {
    return false;
  }
  // These are fine. Make them equal, so that == compares all the rest.
  saved.description = item.description;
  saved.logbook = item.logbook;
  for (std::size_t i = 0; i < item.comments.size(); ++i) {
    saved.comments[i].body = item.comments[i].body;
  }
  return saved == item;
}

// A finding that the change added, or null.
//
// Counts the findings with the same code, the first word of the key. Keys can
// contain the text of the line, so in a damaged file, a good change to that
// line gives an old finding a new key.
const Finding* added_finding(const std::vector<Finding>& before,
                             const std::vector<Finding>& after) {
  const Finding* added = nullptr;
  for (const Finding& finding : after) {
    const auto same_code = [&](const Finding& other) {
      const auto code = [](std::string_view key) { return take_word(key); };
      return code(other.key) == code(finding.key);
    };
    if (std::ranges::count_if(after, same_code) <=
        std::ranges::count_if(before, same_code)) {
      continue;
    }
    // One with a new key is the best to show. There is none if, say, a second
    // heading was added that's the same as an old one.
    if (std::ranges::find(before, finding.key, &Finding::key) == before.end()) {
      return &finding;
    }
    added = &finding;
  }
  return added;
}

// Throws if `text`, the item's new file, doesn't read back as `item` or has
// findings that weren't there `before`. Returns its findings.
std::vector<Finding> check_new_text(std::string_view text, const Item& item,
                                    const std::vector<Finding>& before) {
  ParsedItem saved = parse_item(text, item.id);
  // First, since it says more about what's wrong.
  if (const Finding* finding = added_finding(before, saved.findings)) {
    throw cant_save(item.id, "the new file would have a problem at " +
                                 finding->message + " (" + finding->fix + ")");
  }
  if (!saved.item || !same_item(item, *saved.item)) {
    throw cant_save(item.id,
                    "it would read back differently, as when a title starts "
                    "with TODO, or a description with a log entry or, below a "
                    "log note, with a space or a star");
  }
  return std::move(saved.findings);
}

// What load_items() gets from one file. All empty if the file is ignored.
struct LoadedFile {
  std::optional<Item> item = {};
  std::uint64_t hash = 0; // of the text that `item` was read from
  std::optional<Id> unreadable = {};
  std::vector<Finding> findings = {};
  std::vector<Finding> notes = {};
};

// Whether to compare each file with how jr would write it.
enum class Layout { ignore, check };

LoadedFile load_file(const std::filesystem::path& dir, const std::string& name,
                     Layout layout) {
  std::string_view stem = name;
  if (stem.starts_with('.') || !stem.ends_with(extension)) {
    return {};
  }
  stem.remove_suffix(extension.size());

  const std::optional<Id> id = Id::parse(stem);
  if (!id || id->text() != stem) {
    return {.unreadable = id, .findings = {bad_file_name(name, id)}};
  }

  std::string text;
  try {
    text = read_file(dir / name);
  } catch (const std::system_error& error) {
    if (error.code() == std::errc::no_such_file_or_directory) {
      return {}; // it was deleted after list_dir() saw it
    }
    return {.unreadable = id, .findings = {cant_read_file(*id, error)}};
  }

  ParsedItem parsed = parse_item(text, *id);
  std::vector<Finding> notes;
  if (layout == Layout::check) {
    notes = layout_notes(text, parsed);
  }
  const std::optional<Id> unreadable = parsed.item ? std::nullopt : id;
  return {.item = std::move(parsed.item),
          .hash = content_hash(text),
          .unreadable = unreadable,
          .findings = std::move(parsed.findings),
          .notes = std::move(notes)};
}

std::vector<DirEntry> list_by_name(const std::filesystem::path& dir) {
  std::vector<DirEntry> entries = list_dir(dir);
  std::ranges::sort(entries, {}, &DirEntry::name);
  return entries;
}

// What's in each of these files of `dir`, in the same order.
std::vector<LoadedFile> load_files(const std::filesystem::path& dir,
                                   const std::vector<DirEntry>& entries,
                                   Layout layout) {
  // Each thread takes the next file that nobody has taken yet, until there are
  // none left. A file's result goes in its own place in `files`, so the threads
  // never write to the same one, and the order doesn't depend on their timing.
  std::vector<LoadedFile> files(entries.size());
  std::atomic<std::size_t> next = 0;
  const auto work = [&] {
    for (std::size_t i = next++; i < entries.size(); i = next++) {
      files[i] = load_file(dir, entries[i].name, layout);
    }
  };
  // Threads help even with few cores: most of the time goes to waiting for the
  // system to open files. On Windows, Microsoft Defender may scan a file then,
  // which takes several milliseconds. It always does for a new file, and
  // sometimes again for an old one.
  constexpr std::size_t max_threads = 8;
  constexpr std::size_t files_per_thread = 8; // fewer aren't worth a thread
  const std::size_t threads =
      std::min(entries.size() / files_per_thread, max_threads);
  std::vector<std::future<void>> others;
  for (std::size_t i = 1; i < threads; ++i) { // this thread is the first
    try {
      others.push_back(std::async(std::launch::async, work));
    } catch (const std::system_error&) {
      break; // the system won't start more: the ones there are read all files
    }
  }
  work();
  for (std::future<void>& other : others) {
    other.get(); // waits, and throws what the thread threw, if anything
  }
  return files;
}

LoadedItems combine(std::vector<LoadedFile> files) {
  std::vector<Item> items;
  std::vector<Id> unreadable;
  std::vector<Finding> findings;
  std::vector<Finding> notes;
  std::unordered_map<Id, std::uint64_t> hashes;
  for (LoadedFile& file : files) {
    if (file.item) {
      hashes.emplace(file.item->id, file.hash);
      items.push_back(std::move(*file.item));
    }
    if (file.unreadable) {
      unreadable.push_back(*file.unreadable);
    }
    std::ranges::move(file.findings, std::back_inserter(findings));
    std::ranges::move(file.notes, std::back_inserter(notes));
  }
  return {.snapshot = Snapshot(std::move(items), std::move(unreadable)),
          .findings = std::move(findings),
          .notes = std::move(notes),
          .hashes = std::move(hashes)};
}

const Id& entry_id(const IndexEntry& entry) { return entry.item.id; }

// The entry in `index` for this file, or null if there is none or the file has
// changed since. `index` is sorted by ID.
IndexEntry* find_entry(std::vector<IndexEntry>& index, const DirEntry& file) {
  const auto id = Id::parse(std::string_view(file.name).substr(0, Id::length));
  if (!id || file.name != file_name(*id)) {
    return nullptr;
  }
  const auto found = std::ranges::lower_bound(index, *id, {}, entry_id);
  const bool same = found != index.end() && entry_id(*found) == *id &&
                    found->mtime == file.mtime && found->size == file.size;
  return same ? &*found : nullptr;
}

// Empties what the index doesn't keep, so that an item is the same whether it
// comes from its file or from the index.
void keep_metadata(Item& item) {
  item.tags.clear();
  item.other_properties.clear();
  item.logbook.clear();
  item.description.clear();
  item.comments.clear();
}

} // namespace

LoadedItems load_items(const std::filesystem::path& dir) {
  return combine(load_files(dir, list_by_name(dir), Layout::check));
}

LoadedItems load_metadata(const StoreLayout& store,
                          std::chrono::system_clock::time_point now) {
  // A file that changed after this isn't put in the index: another change could
  // come so soon that the file gets the same time again, and maybe the same
  // size. For an older file, that can't happen. File systems' clocks advance in
  // steps of up to 2 seconds (FAT), and usually far less.
  const std::int64_t recent = file_time(now - std::chrono::seconds(2));

  std::vector<IndexEntry> old_index = load_index(store);
  std::vector<IndexEntry> index;
  std::vector<DirEntry> to_read;
  for (DirEntry& file : list_by_name(store.items)) {
    if (IndexEntry* const entry = find_entry(old_index, file)) {
      index.push_back(std::move(*entry));
    } else {
      to_read.push_back(std::move(file));
    }
  }
  // Fewer if a file changed or was deleted.
  bool index_changed = index.size() != old_index.size();

  // An entry gets the time and size from before its file was read. If the file
  // changes in between, they won't match next time, and it's read again.
  std::vector<LoadedFile> files =
      load_files(store.items, to_read, Layout::ignore);
  for (std::size_t i = 0; i < files.size(); ++i) {
    std::optional<Item>& item = files[i].item;
    if (!item) {
      continue;
    }
    keep_metadata(*item);
    // The index has no findings, so a file that has some stays out of it and
    // is read every time. Otherwise they'd only be reported once.
    if (files[i].findings.empty() && to_read[i].mtime < recent) {
      index.push_back({.mtime = to_read[i].mtime,
                       .size = to_read[i].size,
                       .hash = files[i].hash,
                       .item = std::move(*item)});
      item.reset(); // it comes back from `index` below
      index_changed = true;
    }
  }
  if (index_changed) {
    std::ranges::sort(index, {}, entry_id);
    save_index(store, index);
  }

  for (IndexEntry& entry : index) {
    files.push_back({.item = std::move(entry.item), .hash = entry.hash});
  }
  return combine(std::move(files));
}

std::string read_item_text(const StoreLayout& store, const Id& id) {
  return read_file(item_path(store, id));
}

Item read_item(const StoreLayout& store, const Id& id) {
  ParsedItem parsed = parse_item(read_item_text(store, id), id);
  if (!parsed.item) {
    const Finding& finding = parsed.findings.front();
    throw JrError("can't read " + std::string(id.text()) + " as an item: " +
                      finding.message + " (" + finding.fix + ")",
                  ExitCode::failed);
  }
  return *std::move(parsed.item);
}

void check_new_item(const Item& item) {
  check_new_text(write_item(item), item, {});
}

std::uint64_t save_new_item(const StoreLayout& store, const Item& item,
                            const WriteLock& /*lock*/) {
  const std::filesystem::path path = item_path(store, item.id);
  if (std::filesystem::exists(path)) {
    throw JrError("the file of " + std::string(item.id.text()) +
                      " already exists; try again",
                  ExitCode::busy);
  }
  const std::string text = write_item(item);
  check_new_text(text, item, {});
  atomic_write(path, text, store.cache);
  return content_hash(text);
}

SavedItem save_item(const StoreLayout& store, const Item& old, const Item& item,
                    const WriteLock& /*lock*/, const Clear& clear) {
  const std::filesystem::path path = item_path(store, item.id);
  const std::string old_text = read_if_exists(path);
  const ParsedItem current = parse_item(old_text, item.id);
  if (current.item != old) {
    throw changed_meanwhile(item.id);
  }
  UpdateNotes notes;
  const std::optional<std::string> text =
      update_item(old_text, item, clear, &notes);
  if (!text) {
    // Whether it works without the new description, or without new comments.
    Item old_description = item;
    old_description.description = old.description;
    const bool only_description =
        update_item(old_text, old_description, clear).has_value();
    Item no_new_comments = item;
    if (item.comments.size() > old.comments.size()) {
      no_new_comments.comments.erase(no_new_comments.comments.begin() +
                                         std::ssize(old.comments),
                                     no_new_comments.comments.end());
    }
    const bool only_comments =
        update_item(old_text, no_new_comments, clear).has_value();
    const auto heading =
        std::ranges::find_if(current.findings, [](const Finding& finding) {
          return finding.key.starts_with("second-heading ");
        });
    if (only_description && heading != current.findings.end()) {
      throw cant_save(item.id, "a new description would delete what's at " +
                                   heading->message + " (" + heading->fix +
                                   ")");
    }
    if (only_comments && heading != current.findings.end()) {
      throw cant_save(item.id, "a new comment would go into what's at " +
                                   heading->message + " (" + heading->fix +
                                   ")");
    }
    throw cant_save(item.id,
                    "that would change an existing comment or log entry, or "
                    "text below a second top-level heading");
  }
  // Even if the text is the same: update_item() ignores changes it can't write.
  Item expected = item;
  expected.description.insert(0, notes.moved);
  std::vector<Finding> findings =
      check_new_text(*text, expected, current.findings);
  if (*text != old_text) {
    atomic_write(path, *text, store.cache, [&] {
      if (read_if_exists(path) != old_text) {
        throw changed_meanwhile(item.id);
      }
    });
  }
  return {.removed = std::move(notes.removed),
          .findings = std::move(findings),
          .old_hash = content_hash(old_text),
          .hash = content_hash(*text)};
}

} // namespace jumpring
