#pragma once

#include "cli/args.hpp"
#include "core/error.hpp"
#include "core/id.hpp"
#include "core/prefix_table.hpp"
#include "core/snapshot.hpp"

#include <string>
#include <string_view>
#include <vector>

// Helpers for commands that take an ID, or name other items in their output.
namespace jumpring {

// The only argument of a command that takes one ID, as it was typed: pass it to
// find_id(). Throws JrError if there is none, or more than one. `command` is
// the command's name, for the message.
std::string id_argument(const Args& args, const std::string& command);

// The ID that `text` stands for: a handle or a full ID, in either case, with or
// without a # in front. `ids` is the snapshot's prefix_table(). The ID can be
// that of an unreadable file.
//
// Throws JrError with ExitCode::not_found, or with ExitCode::ambiguous_id and a
// message that lists the matches.
Id find_id(const Snapshot& snapshot, const PrefixTable& ids,
           std::string_view text);

// What find_id() throws for a `text` that stands for no ID, or for several.
JrError no_single_match(const Snapshot& snapshot, const PrefixTable& ids,
                        std::string_view text);

// The IDs that `texts` stand for, as with find_id(). Each one once, in the
// order given.
std::vector<Id> find_ids(const Snapshot& snapshot, const PrefixTable& ids,
                         const std::vector<std::string>& texts);

// The item in one line, without a newline: "A4K TODO Fix the login page". A
// note has "note" for a status. Without the summary: the line only says which
// item it is. Without an item, it says "unreadable" or "missing" instead.
std::string item_line(const Snapshot& snapshot, const PrefixTable& ids,
                      const Id& id);

} // namespace jumpring
