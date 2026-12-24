#include "store/layout.hpp"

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
      cache(root / ".cache"), lock(cache / "lock"),
      gitignore(root / ".gitignore"), gitattributes(root / ".gitattributes") {}

void create_store(const StoreLayout& store) {
  // These also create the store's own directory, and do nothing for a directory
  // that exists.
  std::filesystem::create_directories(store.items);
  std::filesystem::create_directories(store.cache);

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
                    "* text eol=lf\nitems/*.org merge=union\n", store.cache);
  atomic_write(store.projects, "#+JR_FORMAT: 1\n", store.cache);
}

} // namespace jumpring
