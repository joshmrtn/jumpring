#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/item_list.hpp"
#include "cli/run.hpp"
#include "core/error.hpp"
#include "core/item.hpp"
#include "core/org_lines.hpp"
#include "core/search.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jumpring {

namespace {

constexpr std::array find_flags = {
    FlagSpec{.name = "--local", .kind = FlagKind::toggle},
    FlagSpec{.name = "--proj", .kind = FlagKind::list},
    FlagSpec{.name = "-n", .kind = FlagKind::value},
};

Output find(Context& context, const Args& args) {
  const std::vector<std::string>& terms = args.positionals;
  // An empty term would be found in every item.
  if (terms.empty() || std::ranges::any_of(terms, [](std::string_view term) {
        return trim(term).empty();
      })) {
    throw JrError("find needs a text to look for, such as jr find \"write "
                  "lock\"",
                  ExitCode::invalid);
  }
  const std::size_t max_rows = row_limit(args);
  const Search search(terms);
  const ListSource source = load_full_list(context.invocation, args);

  std::vector<const Item*> items; // into the source
  for (const Item& item : source.loaded.snapshot.items()) {
    if (source.scope.contains(item) && search.matches(item)) {
      items.push_back(&item);
    }
  }
  return write_list(source, std::move(items), max_rows, ListColumns::all);
}

constexpr std::string_view find_usage =
    R"(jr find TEXT... [--local] [--proj NAME|all]... [-n ROWS]
    Search titles, summaries, descriptions and comments, also of done items.
)";

constexpr std::string_view find_details =
    R"(Flags:
    --local      leave out the global items (those without a project)
    --proj NAME  this project and the global items, not the current repo's.
                 Repeat it for several; "all" is every project, and "none" only
                 the global items.
    -n ROWS      how many to show at most; 20 if not given

Finds the items that have every TEXT, in any order and any of these places. Part
of a word is enough, so a word's stem finds its other forms too. Put quotes
around a phrase. Upper and lower case are the same, but only for A to Z.

Open items come first, then the done and dropped ones, the last finished first.

Titles and summaries longer than 200 characters are cut off; jr show prints them
in full.

Examples:
    jr find defender scan
    jr find "write lock" --proj all
)";

} // namespace

Command find_command() {
  return {.name = "find",
          .flags = find_flags,
          .handler = find,
          .usage = find_usage,
          .details = find_details};
}

} // namespace jumpring
