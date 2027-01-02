#pragma once

#include "core/id.hpp"
#include "store/layout.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <string_view>

namespace jumpring {

// What someone knows about an item that they were shown.
struct SeenItem {
  // The content_hash() of its file then. With another hash now, the item has
  // changed since.
  std::uint64_t hash = 0;
  // Whether it's still in the agent's context, so that it needn't be shown
  // again. Not after a compaction, but the agent can still work from a summary
  // of the item, and has to hear about changes.
  bool in_context = false;

  friend bool operator==(const SeenItem&, const SeenItem&) = default;
};

using SeenItems = std::map<Id, SeenItem>;

// What was shown under `key`: any text that stands for who saw it, such as the
// ID of an agent's session. Empty if that's nothing yet, or if the file is
// damaged or can't be read: then items are shown once more.
SeenItems load_seen(const StoreLayout& store, std::string_view key);

// Replaces what was shown under `key`. For a new key, also deletes what's kept
// under keys that weren't saved in the 30 days before `now`.
//
// If two processes do this at once, the last one wins: use add_seen() to keep
// what others saved. Returns false if the file can't be written; the items are
// then shown once more.
bool save_seen(const StoreLayout& store, std::string_view key,
               const SeenItems& items,
               std::chrono::system_clock::time_point now);

// Adds `shown` to what was shown under `key`, with save_seen(). Takes a lock of
// its own, so that several processes can do this at once without losing any. An
// item that's lost here is shown once more, but its changes aren't reported.
//
// The lock isn't the store's WriteLock, which the caller may have already.
void add_seen(const StoreLayout& store, std::string_view key,
              const SeenItems& shown,
              std::chrono::system_clock::time_point now);

// An item's file before and after a change, as content_hash().
struct NewVersion {
  std::uint64_t old_hash = 0;
  std::uint64_t new_hash = 0;
};
using NewVersions = std::map<Id, NewVersion>;

// For changes that the one behind `key` knows about without being shown the
// item again. Only for items that they had seen in the old version. Doesn't
// change whether an item is in the context. Takes the same lock as add_seen().
void update_seen(const StoreLayout& store, std::string_view key,
                 const NewVersions& versions,
                 std::chrono::system_clock::time_point now);

// For when an agent's context was compacted: of what was shown under `key`,
// nothing is in the context any more. Takes the same lock as add_seen(). If the
// file can't be read or written, this deletes it.
void forget_context(const StoreLayout& store, std::string_view key,
                    std::chrono::system_clock::time_point now);

} // namespace jumpring
