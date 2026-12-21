#include "core/timestamp.hpp"

#include "doctest/doctest.h"

#include <optional>
#include <string_view>

using jumpring::Date;
using jumpring::Delay;
using jumpring::Interval;
using jumpring::Repeater;
using jumpring::TimeOfDay;
using jumpring::Timestamp;
using jumpring::Unit;

namespace {

Timestamp timestamp(std::string_view text) {
  CAPTURE(text);
  const std::optional<Timestamp> parsed = Timestamp::parse(text);
  REQUIRE(parsed.has_value());
  return *parsed;
}

} // namespace

TEST_CASE("Timestamp::parse reads every part") {
  const Timestamp full = timestamp("<2026-12-22 Tue 09:05-10:30 .+1d/3w --2m>");
  CHECK(full.date == Date::parse("2026-12-22"));
  CHECK(full.time == TimeOfDay{9, 5});
  CHECK(full.end_time == TimeOfDay{10, 30});
  CHECK(full.active);
  CHECK(full.repeater == Repeater{Repeater::Kind::restart,
                                  Interval{1, Unit::day},
                                  Interval{3, Unit::week}});
  CHECK(full.delay == Delay{Interval{2, Unit::month}, true});
}

TEST_CASE("Timestamp::parse leaves absent parts empty") {
  const Timestamp bare = timestamp("[2026-12-22 Tue]");
  CHECK_FALSE(bare.active);
  CHECK_FALSE(bare.time.has_value());
  CHECK_FALSE(bare.end_time.has_value());
  CHECK_FALSE(bare.repeater.has_value());
  CHECK_FALSE(bare.delay.has_value());
}

TEST_CASE("Repeater kinds and units") {
  using Kind = Repeater::Kind;
  const auto repeater = [](std::string_view text) {
    return timestamp(text).repeater.value();
  };
  CHECK(repeater("<2026-12-22 Tue +1w>").kind == Kind::cumulate);
  CHECK(repeater("<2026-12-22 Tue ++1w>").kind == Kind::catch_up);
  CHECK(repeater("<2026-12-22 Tue .+1w>").kind == Kind::restart);
  CHECK(repeater("<2026-12-22 Tue 09:00 +8h>").every ==
        Interval{8, Unit::hour});
  CHECK(repeater("<2026-12-22 Tue +1d>").every == Interval{1, Unit::day});
  CHECK(repeater("<2026-12-22 Tue +2w>").every == Interval{2, Unit::week});
  CHECK(repeater("<2026-12-22 Tue +6m>").every == Interval{6, Unit::month});
  CHECK(repeater("<2026-12-22 Tue +10y>").every == Interval{10, Unit::year});
}

TEST_CASE("What Emacs writes comes back unchanged") {
  for (const std::string_view text :
       {"<2026-12-22 Tue>", "[2026-12-19 Sat 17:40]", "<2026-12-22 Tue 09:05>",
        "<2026-12-22 Tue 09:05-10:30>", "<2026-12-22 Tue +1w>",
        "<2026-12-22 Tue ++2m>", "<2026-12-22 Tue 09:00 .+1y>",
        "<2026-12-22 Tue 09:00 ++8h>", "<2026-12-22 Tue .+1d/3d>",
        "<2026-12-22 Tue -3d>", "<2026-12-22 Tue --3d>", "<2026-12-22 Tue -0d>",
        "<2026-12-22 Tue 09:05-10:30 +1w -3d>"}) {
    CAPTURE(text);
    CHECK(timestamp(text).text() == text);
  }
}

TEST_CASE("Hand-edited timestamps are read, and written the usual way") {
  CHECK(timestamp("<2026-12-22>").text() == "<2026-12-22 Tue>");
  CHECK(timestamp("<2026-12-22 Fri>").text() == "<2026-12-22 Tue>");
  CHECK(timestamp("<2026-12-22 mar.>").text() == "<2026-12-22 Tue>");
  CHECK(timestamp("<2026-12-22 \xE7\x81\xAB>").text() == "<2026-12-22 Tue>");
  CHECK(timestamp("<2026-12-22 9:05>").text() == "<2026-12-22 Tue 09:05>");
  CHECK(timestamp("<2026-12-22 +1w>").text() == "<2026-12-22 Tue +1w>");
  CHECK(timestamp("<2026-12-22  Tue   +1w >").text() == "<2026-12-22 Tue +1w>");
  CHECK(timestamp("<2026-12-22 Tue -3d +1w>").text() ==
        "<2026-12-22 Tue +1w -3d>");
}

TEST_CASE("Timestamp::parse rejects broken timestamps") {
  for (const std::string_view text : {
           "",
           "<",
           "<>",
           "2026-12-22",
           "<2026-12-22 Tue",
           "<2026-12-22 Tue]",
           "[2026-12-22 Tue>",
           "<2026-12-22 Tue> ",
           "< 2026-12-22 Tue>",
           "<2026-12-22Tue>",
           "<2026-02-30 Mon>",
           "<2026-12-22 Tue 24:00>",
           "<2026-12-22 Tue 09:60>",
           "<2026-12-22 Tue 09:5>",
           "<2026-12-22 Tue 09:05->",
           "<2026-12-22 Tue 09:05-10>",
           "<2026-12-22 Tue 09:05 10:30>",
           "<2026-12-22 Tue Wed Thu>",
           "<2026-12-22 Tue +w>",
           "<2026-12-22 Tue +1>",
           "<2026-12-22 Tue +1x>",
           "<2026-12-22 Tue +1w2>",
           "<2026-12-22 Tue +-1w>",
           "<2026-12-22 Tue +++1w>",
           "<2026-12-22 Tue .1w>",
           "<2026-12-22 Tue +1w/>",
           "<2026-12-22 Tue -3d/4d>",
           "<2026-12-22 Tue +1w +2w>",
           "<2026-12-22 Tue -1d -2d>",
           "<2026-12-22 Tue +99999999999d>",
           "<2026-12-22 Tue>--<2026-12-23 Wed>",
       }) {
    CAPTURE(text);
    CHECK_FALSE(Timestamp::parse(text).has_value());
  }
}

TEST_CASE("A repeater of 0 is kept: Emacs cancels a repeater this way") {
  for (const std::string_view text :
       {"<2026-12-22 Tue +0w>", "<2026-12-22 Tue ++0d>",
        "<2026-12-22 Tue .+0m>"}) {
    CAPTURE(text);
    CHECK(timestamp(text).repeater.value().every.n == 0);
    CHECK(timestamp(text).text() == text);
  }
}

TEST_CASE("An hourly repeater without a time still has a readable date") {
  CHECK(timestamp("<2026-12-22 Tue +8h>").text() == "<2026-12-22 Tue +8h>");
}

TEST_CASE("An end time may run past midnight, up to 29:59") {
  for (const std::string_view text :
       {"<2026-12-22 Tue 22:00-24:00>", "<2026-12-22 Tue 23:30-24:30>",
        "<2026-12-22 Tue 23:30-29:59>"}) {
    CAPTURE(text);
    CHECK(timestamp(text).text() == text);
  }
  CHECK_FALSE(Timestamp::parse("<2026-12-22 Tue 23:30-30:00>").has_value());
}

TEST_CASE("A weekday may have a digit or be two words, as in some locales") {
  CHECK(timestamp("<2026-12-22 T3>").text() == "<2026-12-22 Tue>");
  CHECK(timestamp("<2026-12-22 Th 3>").text() == "<2026-12-22 Tue>");
  CHECK(timestamp("<2026-12-22 Th 3 9:05 +1w>").text() ==
        "<2026-12-22 Tue 09:05 +1w>");
}
