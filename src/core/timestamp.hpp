#pragma once

#include "core/date.hpp"

#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace jumpring {

struct TimeOfDay {
  int hour = 0;   // 0 to 23; an end time may go up to 29
  int minute = 0; // 0 to 59

  friend auto operator<=>(const TimeOfDay&, const TimeOfDay&) = default;
};

enum class Unit { hour, day, week, month, year };

// A count and a unit, like 2w.
struct Interval {
  int n = 0;
  Unit unit = Unit::day;

  friend bool operator==(const Interval&, const Interval&) = default;
};

// How a TODO's date moves when it's done.
struct Repeater {
  enum class Kind {
    cumulate, // +1w: one interval on from the old date
    catch_up, // ++1w: as many intervals as it takes to reach the future
    restart,  // .+1w: one interval on from the day it was done
  };

  Kind kind = Kind::cumulate;
  Interval every; // 0 never repeats: Emacs cancels repeaters so
  std::optional<Interval> at_most; // the 3d in .+1d/3d, used by org habits

  friend bool operator==(const Repeater&, const Repeater&) = default;
};

// How long before a deadline the org agenda starts to show it (or, on a
// scheduled date, how long after). jr doesn't use it, only keeps it.
struct Delay {
  Interval by;
  bool first_only = false; // --3d: only for a repeater's first occurrence

  friend bool operator==(const Delay&, const Delay&) = default;
};

// One org timestamp: <2026-12-22 Tue 09:00-10:30 +1w -3d>.
struct Timestamp {
  Date date;
  std::optional<TimeOfDay> time = {};
  // Only together with `time`. Past midnight, org counts on: 23:30-24:30.
  std::optional<TimeOfDay> end_time = {};
  bool active = true; // <...>; false is [...]
  std::optional<Repeater> repeater = {};
  std::optional<Delay> delay = {};

  // `text` is the whole timestamp, brackets included. The weekday may be
  // missing, wrong or in another language: it's ignored, since the date
  // determines it.
  static std::optional<Timestamp> parse(std::string_view text);

  // The form Emacs writes.
  [[nodiscard]] std::string text() const;

  friend bool operator==(const Timestamp&, const Timestamp&) = default;
};

// The words where a timestamp has its weekday, apart from an English one, which
// is what jr writes. They're lost when the timestamp is written again.
struct WeekdayWords {
  // Maybe a weekday in another language (mar. or Th 3), maybe not.
  std::string_view unknown = {};
  // Can't belong to a weekday: "ask Bob" in <2026-12-22 ask Bob>.
  std::string_view extra = {};
};

// `text` is a timestamp that Timestamp::parse() can read.
WeekdayWords weekday_words(std::string_view text);

} // namespace jumpring
