#pragma once

#include <filesystem>

namespace jumpring {

// Where everything in the store is.
struct StoreLayout {
  explicit StoreLayout(const std::filesystem::path& root);

  std::filesystem::path items;     // directory, one file per item
  std::filesystem::path projects;  // file, the project registry
  std::filesystem::path cache;     // directory, not synced, safe to delete
  std::filesystem::path lock;      // file for WriteLock, in `cache`
  std::filesystem::path index;     // file for load_index(), in `cache`
  std::filesystem::path paths;     // file for load_path_cache(), in `cache`
  std::filesystem::path seen;      // directory for load_seen(), in `cache`
  std::filesystem::path seen_lock; // file for add_seen(), in `cache`
  std::filesystem::path gitignore;
  std::filesystem::path gitattributes;
};

// Creates the store, or whatever a crash left out while creating it. Call this
// before using the store, for reading too. Files that exist are never changed.
//
// Once the store is complete, this only recreates missing directories: a fresh
// git clone has no .cache/, and no items/ if there are no items yet. A deleted
// .gitignore or .gitattributes stays deleted, since those are the user's.
//
// On POSIX, a new store can only be opened by its owner, and so can a new
// .cache/, whatever store it's in. The permissions of a directory that exists
// are the user's choice, and stay as they are.
//
// Takes the write lock only if there are files to create. Throws JrError if
// it's busy, and std::system_error if something can't be created.
void create_store(const StoreLayout& store);

} // namespace jumpring
