#include "store/repo.hpp"

#include <filesystem>
#include <optional>
#include <utility>

namespace jumpring {

std::optional<std::filesystem::path>
find_repo(const std::filesystem::path& path) {
  std::filesystem::path dir = path;
  while (!std::filesystem::exists(dir / ".git")) {
    std::filesystem::path parent = dir.parent_path();
    if (parent == dir) { // the root is its own parent
      return std::nullopt;
    }
    dir = std::move(parent);
  }
  return dir;
}

} // namespace jumpring
