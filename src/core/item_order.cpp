#include "core/item_order.hpp"

#include <optional>
#include <utility>

namespace jumpring {
namespace {

// Without a time, it's the start of the day.
auto moment(const Timestamp& timestamp) {
  return std::pair(timestamp.date, timestamp.time.value_or(TimeOfDay()));
}

// Whether `a` is earlier than `b`. No timestamp counts as neither.
bool is_earlier(const std::optional<Timestamp>& a,
                const std::optional<Timestamp>& b) {
  return a && b && moment(*a) < moment(*b);
}

} // namespace

int effective_priority(const Item& item) {
  constexpr int default_priority = 2;
  return item.priority.value_or(default_priority);
}

bool goes_above(const Item& a, const Item& b) {
  if (is_open(a) != is_open(b)) {
    return is_open(a);
  }
  if (!is_open(a)) {
    if (a.closed.has_value() != b.closed.has_value()) {
      return a.closed.has_value();
    }
    if (is_earlier(a.closed, b.closed)) {
      return false;
    }
    if (is_earlier(b.closed, a.closed)) {
      return true;
    }
    return a.id < b.id;
  }
  if (a.kind != b.kind) {
    return a.kind == Kind::todo;
  }
  const bool notes = a.kind == Kind::note;
  if (!notes) {
    const int priority_a = effective_priority(a);
    const int priority_b = effective_priority(b);
    if (priority_a != priority_b) {
      return priority_a < priority_b;
    }
    if (a.deadline.has_value() != b.deadline.has_value()) {
      return a.deadline.has_value();
    }
    if (is_earlier(a.deadline, b.deadline)) {
      return true;
    }
    if (is_earlier(b.deadline, a.deadline)) {
      return false;
    }
  }
  if (a.created.has_value() != b.created.has_value()) {
    return a.created.has_value();
  }
  if (is_earlier(a.created, b.created)) {
    return !notes;
  }
  if (is_earlier(b.created, a.created)) {
    return notes;
  }
  return a.id < b.id;
}

} // namespace jumpring
