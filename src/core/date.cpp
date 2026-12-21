#include "core/date.hpp"

#include <array>
#include <cstddef>

namespace jumpring {
namespace {

// Days are counted from 0000-03-01. Starting the year in March puts the leap
// day at its very end, so the days before each month never depend on it.
// January and February belong to the previous March-based year.

struct Civil {
  std::int64_t year;
  std::int64_t month; // 1 to 12
  std::int64_t day;   // 1 to 31
};

// Days from March 1 to the 1st of a month, counting March as 0. The months
// from March on repeat 31, 30, 31, 30, 31 (153 days); the division
// reproduces that pattern: 0, 31, 61, 92, 122, 153, ...
constexpr std::int64_t days_before_month(std::int64_t months_since_march) {
  return (153 * months_since_march + 2) / 5;
}

// A day past the end of its month counts on into the next one.
constexpr std::int64_t to_days(const Civil& date) {
  const bool before_march = date.month < 3;
  const std::int64_t year = before_march ? date.year - 1 : date.year;
  const std::int64_t month = before_march ? date.month + 9 : date.month - 3;
  return year * 365 + year / 4 - year / 100 + year / 400 +
         days_before_month(month) + date.day - 1;
}

constexpr std::int64_t first_day = to_days({.year = 1, .month = 1, .day = 1});
constexpr std::int64_t last_day =
    to_days({.year = 9999, .month = 12, .day = 31});

constexpr Civil to_civil(std::int64_t days) {
  // 146,097 days are exactly 400 years. Within those, take the leap days out
  // (one per 1,460 days, except each 100th year, except the 400th) so that
  // what's left divides evenly by 365.
  const std::int64_t cycle = days / 146'097;
  const std::int64_t rest = days % 146'097;
  const std::int64_t year =
      (rest - rest / 1'460 + rest / 36'524 - rest / 146'096) / 365;
  const std::int64_t day_of_year = rest - (year * 365 + year / 4 - year / 100);
  // The inverse of days_before_month().
  const std::int64_t month = (5 * day_of_year + 2) / 153;
  const bool before_march = month >= 10;
  return {.year = cycle * 400 + year + (before_march ? 1 : 0),
          .month = before_march ? month - 9 : month + 3,
          .day = day_of_year - days_before_month(month) + 1};
}

// The number written by `length` digits from `start`, or -1.
int digits(std::string_view text, std::size_t start, std::size_t length) {
  int value = 0;
  for (const char c : text.substr(start, length)) {
    if (c < '0' || c > '9') {
      return -1;
    }
    value = value * 10 + (c - '0');
  }
  return value;
}

std::string padded(std::int64_t value, std::size_t width) {
  const std::string number = std::to_string(value);
  return std::string(width - number.size(), '0') + number;
}

} // namespace

std::optional<Date> Date::parse(std::string_view text) {
  if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
    return std::nullopt;
  }
  const int year = digits(text, 0, 4);
  const int month = digits(text, 5, 2);
  const int day = digits(text, 8, 2);
  if (year < 1 || month < 1 || month > 12 || day < 1) {
    return std::nullopt;
  }
  const std::int64_t days = to_days({.year = year, .month = month, .day = day});
  // Feb 30 would roll over into March; a real day keeps its month.
  if (to_civil(days).month != month) {
    return std::nullopt;
  }
  return from_days(days);
}

std::string Date::text() const {
  const Civil date = to_civil(days_);
  return padded(date.year, 4) + '-' + padded(date.month, 2) + '-' +
         padded(date.day, 2);
}

std::string_view Date::weekday() const {
  // 0000-03-01, day 0, was a Wednesday.
  static constexpr std::array<std::string_view, 7> names = {
      "Wed", "Thu", "Fri", "Sat", "Sun", "Mon", "Tue"};
  return names[static_cast<std::size_t>(days_ % 7)];
}

std::optional<Date> Date::add_days(std::int64_t n) const {
  // Compared this way round because days_ + n could overflow.
  if (n < first_day - days_ || n > last_day - days_) {
    return std::nullopt;
  }
  return from_days(days_ + n);
}

std::optional<Date> Date::add_months(std::int64_t n) const {
  // More than 9999 years: out of range, and could overflow below.
  constexpr std::int64_t all_months = 119'988;
  if (n < -all_months || n > all_months) {
    return std::nullopt;
  }
  const Civil date = to_civil(days_);
  const std::int64_t months = date.year * 12 + (date.month - 1) + n;
  if (months < 12) { // before year 1
    return std::nullopt;
  }
  return from_days(to_days(
      {.year = months / 12, .month = months % 12 + 1, .day = date.day}));
}

std::optional<Date> Date::from_days(std::int64_t days) {
  if (days < first_day || days > last_day) {
    return std::nullopt;
  }
  return Date(static_cast<std::int32_t>(days));
}

} // namespace jumpring
