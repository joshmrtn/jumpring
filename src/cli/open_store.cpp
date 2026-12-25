#include "cli/open_store.hpp"

#include "cli/run.hpp"
#include "core/error.hpp"
#include "store/layout.hpp"

#include <filesystem>
#include <string>

namespace jumpring {

namespace {

std::filesystem::path store_root(const Invocation& invocation) {
  const auto dir = invocation.env.find("JR_DIR");
  if (dir != invocation.env.end() && !dir->second.empty()) {
    // As char8_t, because Windows takes plain char for its old encoding.
    const std::u8string utf8(dir->second.begin(), dir->second.end());
    // Joining with an absolute path gives just that path.
    return invocation.cwd / std::filesystem::path(utf8);
  }
  if (invocation.home.empty()) {
    throw JrError("can't find your home directory; set JR_DIR to where the "
                  "items should be",
                  ExitCode::failed);
  }
  return invocation.home / ".jr";
}

} // namespace

StoreLayout open_store(const Invocation& invocation) {
  StoreLayout store(store_root(invocation));
  create_store(store);
  return store;
}

} // namespace jumpring
