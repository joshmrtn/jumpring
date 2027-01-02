#pragma once

#include "core/id.hpp"
#include "store/layout.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <string_view>

namespace jumpring {

// Items that someone has been shown, each with the content_hash() its file had
// then. With another hash now, the item has changed since.
using SeenItems = std::map<Id, std::uint64_t>;

// What was shown under `key`: any text that stands for who saw it, such as the
// ID of an agent's session. Empty if that's nothing yet, or if the file is
// damaged or can't be read: then items are shown once more.
SeenItems load_seen(const StoreLayout& store, std::string_view key);

// Replaces what was shown under `key`. For a new key, also deletes what's kept
// under keys that weren't saved in the 30 days before `now`.
//
// If two processes do this at once, the last one wins: use add_seen() to keep
// what others saved. Does nothing if the file can't be written.
void save_seen(const StoreLayout& store, std::string_view key,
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

} // namespace jumpring
