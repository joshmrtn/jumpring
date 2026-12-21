#include "core/id.hpp"

#include <algorithm>
#include <cstdint>

namespace jumpring {
namespace {

// Crockford base32: the digits and upper-case letters without I, L, O, U.
constexpr std::string_view alphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
static_assert(alphabet.size() == 32);

// ASCII only; std::toupper depends on the locale.
char to_upper(char c) {
  return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
}

std::string_view prefix(const Id& id, std::size_t length) {
  return id.text().substr(0, length);
}

// An all-digit handle would read like a GitHub issue number (#142).
bool starts_with_number(const Id& id) {
  return std::ranges::all_of(prefix(id, Id::min_handle_length),
                             [](char c) { return c >= '0' && c <= '9'; });
}

// How many prefixes of this length generate() may use: 31,768 of length 3,
// and 32 times more for each further character.
std::uint64_t usable_prefixes(std::size_t length) {
  std::uint64_t count = 32 * 32 * 32 - 10 * 10 * 10;
  for (std::size_t i = Id::min_handle_length; i < length; ++i) {
    count *= 32;
  }
  return count;
}

bool all_prefixes_taken(std::span<const Id> taken, std::size_t length) {
  const std::uint64_t usable = usable_prefixes(length);
  if (taken.size() < usable) {
    return false; // the usual case: no need to count
  }
  // Count distinct prefixes, not IDs: two machines can pick the same prefix
  // between syncs. Sorting puts equal prefixes next to each other.
  std::uint64_t used = 0;
  std::string_view previous;
  for (const Id& id : taken) {
    const std::string_view current = prefix(id, length);
    if (current != previous && !starts_with_number(id)) {
      ++used;
    }
    previous = current;
  }
  return used == usable;
}

bool is_prefix_taken(std::span<const Id> taken, std::string_view wanted) {
  // The first ID not sorted before `wanted` has that prefix if any ID does.
  const auto it = std::ranges::lower_bound(
      taken, wanted, {}, [](const Id& id) { return id.text(); });
  return it != taken.end() && it->text().starts_with(wanted);
}

} // namespace

std::optional<Id> Id::parse(std::string_view text) {
  if (text.size() != length) {
    return std::nullopt;
  }
  Chars chars{};
  std::ranges::transform(text, chars.begin(), to_upper);
  const bool valid = std::ranges::all_of(
      chars, [](char c) { return alphabet.find(c) != alphabet.npos; });
  return valid ? std::optional(Id(chars)) : std::nullopt;
}

Id Id::generate(std::mt19937_64& rng, std::span<const Id> taken) {
  std::size_t unique_length = min_handle_length;
  while (unique_length < length && all_prefixes_taken(taken, unique_length)) {
    ++unique_length;
  }
  while (true) {
    // One draw is 64 random bits; each character uses 5 of them.
    std::uint64_t bits = rng();
    Chars chars{};
    for (char& c : chars) {
      c = alphabet[bits % 32];
      bits /= 32;
    }
    const Id id(chars);
    if (!starts_with_number(id) &&
        !is_prefix_taken(taken, prefix(id, unique_length))) {
      return id;
    }
  }
}

} // namespace jumpring
