#include "store/layout.hpp"

#include "platform/platform.hpp"
#include "store/fs.hpp"
#include "store/lock.hpp"

#include <filesystem>
#include <string_view>

namespace jumpring {

namespace {

void create_if_missing(const std::filesystem::path& file, std::string_view text,
                       const std::filesystem::path& temp_dir) {
  if (!std::filesystem::exists(file)) {
    atomic_write(file, text, temp_dir);
  }
}

} // namespace

StoreLayout::StoreLayout(const std::filesystem::path& root)
    : items(root / "items"), projects(root / "projects.org"),
      cache(root / ".cache"), lock(cache / "lock"), index(cache / "index"),
      paths(cache / "paths"), seen(cache / "seen"),
      seen_lock(cache / "seen-lock"), gitignore(root / ".gitignore"),
      gitattributes(root / ".gitattributes") {}

void create_store(const StoreLayout& store) {
  // None of these do anything for a directory that exists. The store's own
  // directory needs a parent to be created in, and a relative path like "jr"
  // only has one once it's absolute.
  const std::filesystem::path root =
      std::filesystem::absolute(store.items).parent_path();
  std::filesystem::create_directories(root.parent_path());
  create_private_dir(root);
  std::filesystem::create_directories(store.items);
  // Private even if the store isn't: the index has the titles of all items,
  // also of those whose own files are private.
  create_private_dir(store.cache);

  // projects.org is written last, so if it exists, the store is complete.
  if (std::filesystem::exists(store.projects)) {
    return;
  }
  const WriteLock lock(store.lock);
  // Another process may have created the store while this one waited.
  if (std::filesystem::exists(store.projects)) {
    return;
  }
  create_if_missing(store.gitignore, "/.cache/\n", store.cache);
  create_if_missing(store.gitattributes,
                    "* text eol=lf\nitems/*.org merge=union\n"
                    "projects.org merge=union\n",
                    store.cache);
  atomic_write(store.projects, "#+JR_FORMAT: 1\n", store.cache);
}

} // namespace jumpring
