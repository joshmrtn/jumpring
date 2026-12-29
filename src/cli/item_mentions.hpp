#pragma once

#include "core/item.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"

#include <string>
#include <string_view>

// Helpers for commands that save an item. `ids` is the snapshot's
// prefix_table().
namespace jumpring {

// Checks the mentions in text that the user gave. Throws JrError if any of them
// stands for no item, or for several: the message has all of those. `what`
// names the text in the message.
void check_mentions(const Snapshot& snapshot, const PrefixTable& ids,
                    std::string_view text, const std::string& what);

// Writes the mentions in the item's description and comments as full IDs, so
// that a new item can't change what they mean. Leaves those that don't stand
// for exactly one item: they may have been typed by hand.
//
// Returns a line for each short one, once per item, to show when the item is
// saved: "#a4k -> A4K TODO Fix the login page". A word like #perf can turn out
// to be a mention by accident, and this is how the user sees that.
std::string expand_item_mentions(const Snapshot& snapshot,
                                 const PrefixTable& ids, Item& item);

} // namespace jumpring
