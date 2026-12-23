#pragma once

#include <array>
#include <compare>
#include <cstddef>
#include <functional>
#include <optional>
#include <random>
#include <span>
#include <string_view>

namespace jumpring {

// An item's permanent name: 8 Crockford base32 characters, stored in upper
// case. Only parse() and generate() make one, so every Id is valid.
class Id {
public:
  static constexpr std::size_t length = 8;
  static constexpr std::size_t min_handle_length = 3;

  // Accepts either case. Rejects I, L, O and U rather than reading them as
  // 1, 1, 0 and V, so fewer ordinary words look like IDs.
  static std::optional<Id> parse(std::string_view text);

  // Returns a random ID that shares its first 3 characters with no ID in
  // `taken`, and whose first 3 characters aren't all digits. Once every
  // 3-character prefix is used, the first 4 are unique instead, then 5, and
  // so on. `taken` must be sorted.
  static Id generate(std::mt19937_64& rng, std::span<const Id> taken);

  // The view points into this Id: don't keep it longer than the Id.
  [[nodiscard]] std::string_view text() const {
    return {chars_.data(), chars_.size()};
  }

  // Compares chars_, so IDs sort like their text.
  friend auto operator<=>(const Id&, const Id&) = default;

private:
  using Chars = std::array<char, length>;
  explicit Id(const Chars& chars) : chars_(chars) {}

  Chars chars_;
};

} // namespace jumpring

// Lets Id be a key in std::unordered_map and std::unordered_set.
template <> struct std::hash<jumpring::Id> {
  std::size_t operator()(const jumpring::Id& id) const noexcept {
    return std::hash<std::string_view>{}(id.text());
  }
};
