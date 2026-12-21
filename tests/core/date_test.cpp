#include "core/date.hpp"

#include "doctest/doctest.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

using jumpring::Date;

namespace {

Date date(std::string_view text) { return Date::parse(text).value(); }

std::string plus_days(std::string_view text, std::int64_t n) {
  return date(text).add_days(n).value().text();
}

std::string plus_months(std::string_view text, std::int64_t n) {
  return date(text).add_months(n).value().text();
}

} // namespace

TEST_CASE("Date::parse reads real days and text() writes them back") {
  for (const std::string_view text :
       {"0001-01-01", "1970-01-01", "2000-02-29", "2024-02-29", "2026-12-22",
        "9999-12-31"}) {
    CAPTURE(text);
    const std::optional<Date> parsed = Date::parse(text);
    REQUIRE(parsed.has_value());
    CHECK(parsed->text() == text);
  }
}

TEST_CASE("Date::parse rejects days that don't exist") {
  for (const std::string_view text :
       {"2026-02-29", "1900-02-29", "2026-02-30", "2026-04-31", "2026-01-32",
        "2026-01-00", "2026-00-10", "2026-13-10", "0000-01-01"}) {
    CAPTURE(text);
    CHECK_FALSE(Date::parse(text).has_value());
  }
}

TEST_CASE("Date::parse rejects any other form") {
  for (const std::string_view text :
       {"", "2026", "2026-1-2", "26-12-22", "2026/12/22", "2026-12-22 ",
        " 2026-12-22", "2026-12-2x", "2026-+1-22", "-026-12-22"}) {
    CAPTURE(text);
    CHECK_FALSE(Date::parse(text).has_value());
  }
}

TEST_CASE("Date::weekday") {
  CHECK(date("1970-01-01").weekday() == "Thu");
  CHECK(date("2000-02-29").weekday() == "Tue");
  CHECK(date("2026-12-20").weekday() == "Sun");
  CHECK(date("2026-12-21").weekday() == "Mon");
  CHECK(date("0001-01-01").weekday() == "Mon");
}

TEST_CASE("Dates sort by day") {
  CHECK(date("2026-12-31") < date("2027-01-01"));
  CHECK(date("2026-12-31") == date("2026-12-31"));
}

TEST_CASE("Date::add_days crosses months, years and leap days") {
  CHECK(plus_days("2026-12-22", 0) == "2026-12-22");
  CHECK(plus_days("2026-12-31", 1) == "2027-01-01");
  CHECK(plus_days("2026-02-28", 1) == "2026-03-01");
  CHECK(plus_days("2024-02-28", 1) == "2024-02-29");
  CHECK(plus_days("2027-01-01", -1) == "2026-12-31");
  CHECK(plus_days("2026-12-22", 14) == "2027-01-05");
  CHECK(plus_days("2000-01-01", 146'097) == "2400-01-01"); // 400 years
}

TEST_CASE("Date::add_months keeps the day of the month") {
  CHECK(plus_months("2026-12-22", 1) == "2027-01-22");
  CHECK(plus_months("2026-01-22", -1) == "2025-12-22");
  CHECK(plus_months("2026-12-22", 12) == "2027-12-22");
  CHECK(plus_months("2026-01-31", 2) == "2026-03-31");
}

TEST_CASE("Date::add_months rolls over like Emacs instead of clamping") {
  CHECK(plus_months("2026-01-31", 1) == "2026-03-03");
  CHECK(plus_months("2024-01-31", 1) == "2024-03-02");
  CHECK(plus_months("2026-03-31", 1) == "2026-05-01");
  CHECK(plus_months("2026-03-31", -1) == "2026-03-03");
  CHECK(plus_months("2024-02-29", 12) == "2025-03-01");
  CHECK(plus_months("2024-02-29", 48) == "2028-02-29");
}

TEST_CASE("Date arithmetic returns nothing outside years 1 to 9999") {
  CHECK_FALSE(date("9999-12-31").add_days(1).has_value());
  CHECK_FALSE(date("0001-01-01").add_days(-1).has_value());
  CHECK_FALSE(date("9999-12-01").add_months(1).has_value());
  CHECK_FALSE(date("0001-01-01").add_months(-1).has_value());
  CHECK_FALSE(date("2026-12-22").add_days(INT64_MAX).has_value());
  CHECK_FALSE(date("2026-12-22").add_days(INT64_MIN).has_value());
  CHECK_FALSE(date("2026-12-22").add_months(INT64_MAX).has_value());
  CHECK_FALSE(date("2026-12-22").add_months(INT64_MIN).has_value());
}
