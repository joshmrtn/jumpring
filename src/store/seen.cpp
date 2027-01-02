#include "store/seen.hpp"

#include "core/hash.hpp"
#include "platform/platform.hpp"
#include "store/fs.hpp"
#include "store/lock.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>

namespace jumpring {

namespace {

// Raise the number with every change to the format.
constexpr std::string_view header = "jumpring seen 2\n";

// Named after the key's hash, since the key itself can have characters that a
// file name can't, or lead out of the directory.
std::filesystem::path seen_file(const StoreLayout& store,
                                std::string_view key) {
  return store.seen / std::to_string(content_hash(key));
}

// At the end of an item's line if it's in the context.
constexpr std::string_view context_mark = " in-context";

// Reads what save_seen() wrote: a line with the version, then lines with an ID,
// a space, a hash, and perhaps the mark. Nothing if any of it is damaged.
std::optional<SeenItems> parse_seen(std::string_view text) {
  if (!text.starts_with(header)) {
    return std::nullopt;
  }
  text.remove_prefix(header.size());

  SeenItems items;
  while (!text.empty()) {
    const std::size_t newline = text.find('\n');
    if (newline == text.npos) {
      return std::nullopt; // the last line was cut off
    }
    std::string_view line = text.substr(0, newline);
    text.remove_prefix(newline + 1);
    SeenItem item;
    item.in_context = line.ends_with(context_mark);
    if (item.in_context) {
      line.remove_suffix(context_mark.size());
    }
    const std::size_t space = std::min(line.find(' '), line.size());
    const std::optional<Id> id = Id::parse(line.substr(0, space));
    const char* const end = line.data() + line.size();
    const auto [stop, error] = std::from_chars(
        line.data() + std::min(space + 1, line.size()), end, item.hash);
    if (!id || error != std::errc() || stop != end) {
      return std::nullopt;
    }
    items.insert_or_assign(*id, item);
  }
  return items;
}

void forget_old_keys(const StoreLayout& store,
                     std::chrono::system_clock::time_point now) {
  const std::int64_t oldest = file_time(now - std::chrono::days(30));
  for (const DirEntry& file : list_dir(store.seen)) {
    if (file.mtime < oldest) {
      std::error_code ignored; // it's tried again for the next new key
      std::filesystem::remove(store.seen / file.name, ignored);
    }
  }
}

// Null if the lock can't be had.
std::unique_ptr<WriteLock> lock_if_possible(const std::filesystem::path& file) {
  try {
    return std::make_unique<WriteLock>(file);
  } catch (const std::runtime_error&) { // JrError or std::system_error
    return nullptr;
  }
}

// Loads what was shown under `key`, lets `change` change it, and saves that if
// it's different. With a lock, so that nothing is lost if others do the same.
// Returns false if the file can't be read or written.
bool change_seen(const StoreLayout& store, std::string_view key,
                 std::chrono::system_clock::time_point now,
                 const std::function<void(SeenItems&)>& change) {
  // Goes on without one if need be: most likely, nobody else is saving now.
  const std::unique_ptr<WriteLock> lock = lock_if_possible(store.seen_lock);
  SeenItems seen;
  try {
    // Empty if it's missing or damaged. If it can't be read just now, leave it
    // alone: writing it would lose the other items.
    seen =
        parse_seen(read_if_exists(seen_file(store, key))).value_or(SeenItems());
  } catch (const std::system_error&) {
    return false;
  }
  const SeenItems before = seen;
  change(seen);
  return seen == before || save_seen(store, key, seen, now);
}

} // namespace

SeenItems load_seen(const StoreLayout& store, std::string_view key) {
  try {
    return parse_seen(read_file(seen_file(store, key))).value_or(SeenItems());
  } catch (const std::system_error&) {
    return {}; // missing, as for a new key, or it can't be read
  }
}

bool save_seen(const StoreLayout& store, std::string_view key,
               const SeenItems& items,
               std::chrono::system_clock::time_point now) {
  std::string text(header);
  for (const auto& [id, item] : items) {
    text += std::string(id.text()) + " " + std::to_string(item.hash);
    text += item.in_context ? context_mark : "";
    text += '\n';
  }
  const std::filesystem::path file = seen_file(store, key);
  try {
    std::filesystem::create_directory(store.seen);
    const bool is_new = !std::filesystem::exists(file);
    atomic_write(file, text, store.cache);
    if (is_new) {
      forget_old_keys(store, now);
    }
    return true;
  } catch (const std::system_error&) {
    return false;
  }
}

void add_seen(const StoreLayout& store, std::string_view key,
              const SeenItems& shown,
              std::chrono::system_clock::time_point now) {
  change_seen(store, key, now, [&](SeenItems& seen) {
    for (const auto& [id, item] : shown) {
      seen.insert_or_assign(id, item);
    }
  });
}

void update_seen(const StoreLayout& store, std::string_view key,
                 const NewVersions& versions,
                 std::chrono::system_clock::time_point now) {
  change_seen(store, key, now, [&](SeenItems& seen) {
    for (const auto& [id, version] : versions) {
      const auto found = seen.find(id);
      if (found != seen.end() && found->second.hash == version.old_hash) {
        found->second.hash = version.new_hash;
      }
    }
  });
}

void forget_context(const StoreLayout& store, std::string_view key,
                    std::chrono::system_clock::time_point now) {
  const bool saved = change_seen(store, key, now, [](SeenItems& seen) {
    for (auto& [id, item] : seen) {
      item.in_context = false;
    }
  });
  if (!saved) {
    // Else the agent would never be shown those items again. Without the file,
    // it isn't told about changes until then, but that's the lesser loss.
    std::error_code ignored;
    std::filesystem::remove(seen_file(store, key), ignored);
  }
}

} // namespace jumpring
