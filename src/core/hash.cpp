#include "core/hash.hpp"

namespace jumpring {

// 64-bit FNV-1a, by Fowler, Noll and Vo. Each byte is mixed in with an XOR, and
// the multiplication then spreads it over the higher bits. Both numbers are
// part of the algorithm: http://www.isthe.com/chongo/tech/comp/fnv/
//
// Kept in files, so changing it makes every old hash look like a change.
std::uint64_t content_hash(std::string_view text) {
  std::uint64_t hash = 0xcbf29ce484222325;
  for (const char c : text) {
    hash ^= static_cast<unsigned char>(c); // not a negative number
    hash *= 0x100000001b3; // unsigned, so what doesn't fit is dropped
  }
  return hash;
}

} // namespace jumpring
