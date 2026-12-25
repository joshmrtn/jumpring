#include "cli/date_value.hpp"

#include "core/error.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <system_error>

namespace jumpring {

namespace {

// The 3d in +3d.
struct Offset {
  std::uint32_t n;
  char unit; // d, w, m or y
};

std::optional<Offset> parse_offset(std::string_view text) {
  if (!text.starts_with('+')) {
    return std::nullopt;
  }
  text.remove_prefix(1);
  // Unsigned, because from_chars would accept a minus sign otherwise.
  std::uint32_t n = 0;
  const auto [rest, error] =
      std::from_chars(text.data(), text.data() + text.size(), n);
  if (error == std::errc::invalid_argument) {
    return std::nullopt;
  }
  text.remove_prefix(static_cast<std::size_t>(rest - text.data()));
  if (text != "d" && text != "w" && text != "m" && text != "y") {
    return std::nullopt;
  }
  if (error == std::errc::result_out_of_range) {
    // Any number this big ends up after the year 9999.
    n = std::numeric_limits<std::uint32_t>::max();
  }
  return Offset{.n = n, .unit = text.front()};
}

// Nothing if the result is after the year 9999.
std::optional<Date> add(const Date& date, const Offset& offset) {
  const std::int64_t n = offset.n; // 64 bits, so that n * 12 fits
  switch (offset.unit) {
  case 'd':
    return date.add_days(n);
  case 'w':
    return date.add_days(n * 7);
  case 'm':
    return date.add_months(n);
  default:
    return date.add_months(n * 12);
  }
}

} // namespace

Date date_value(std::string_view text, const Date& today,
                const std::string& flag) {
  if (const std::optional<Date> date = Date::parse(text)) {
    return *date;
  }
  const std::optional<Offset> offset = parse_offset(text);
  if (!offset) {
    throw JrError(flag + ": \"" + std::string(text) +
                      "\" isn't a date; write one like 2027-01-04, or count "
                      "from today: +3d, +2w, +1m, +1y",
                  ExitCode::invalid);
  }
  const std::optional<Date> date = add(today, *offset);
  if (!date) {
    throw JrError(flag + ": " + std::string(text) + " is after the year 9999",
                  ExitCode::invalid);
  }
  return *date;
}

} // namespace jumpring
