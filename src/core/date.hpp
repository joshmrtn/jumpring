#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace jumpring {

// A calendar date from 0001-01-01 to 9999-12-31. Every Date is a real day:
// parse() rejects Feb 30, and the arithmetic returns nothing when the result
// is out of range.
class Date {
public:
  // Exactly YYYY-MM-DD.
  static std::optional<Date> parse(std::string_view text);

  [[nodiscard]] std::string text() const;

  // Mon, Tue, ...: always English, whatever the locale.
  [[nodiscard]] std::string_view weekday() const;

  [[nodiscard]] std::optional<Date> add_days(std::int64_t n) const;

  // A day past the end of the month rolls over, as in Emacs: Jan 31 + 1 month
  // is "Feb 31", so Mar 3 (Mar 2 in a leap year). A year is 12 months.
  [[nodiscard]] std::optional<Date> add_months(std::int64_t n) const;

  friend auto operator<=>(const Date&, const Date&) = default;

private:
  explicit Date(std::int32_t days) : days_(days) {}
  static std::optional<Date> from_days(std::int64_t days);

  std::int32_t days_; // since 0000-03-01
};

} // namespace jumpring
