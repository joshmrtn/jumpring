#include "cli/comment_value.hpp"

#include "cli/author.hpp"
#include "cli/long_text.hpp"

#include <utility>

namespace jumpring {

std::optional<std::string> comment_value(const Invocation& invocation,
                                         const Args& args) {
  const std::optional<std::string> text = args.value("-c");
  return text ? std::optional(long_text(invocation, *text, "the comment"))
              : std::nullopt;
}

void add_comment(Item& item, const Invocation& invocation, std::string text) {
  item.comments.push_back({.time = {.date = invocation.today,
                                    .time = invocation.time,
                                    .active = false},
                           .author = author(invocation),
                           .body = std::move(text)});
}

} // namespace jumpring
