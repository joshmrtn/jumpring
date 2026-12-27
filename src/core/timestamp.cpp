#include "core/timestamp.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <system_error>
#include <vector>

namespace jumpring {
namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }

// The take_ functions read something from the front of `text` and remove it.

bool take(std::string_view& text, std::string_view expected) {
  if (!text.starts_with(expected)) {
    return false;
  }
  text.remove_prefix(expected.size());
  return true;
}

std::optional<int> take_number(std::string_view& text) {
  if (text.empty() || !is_digit(text.front())) {
    return std::nullopt; // from_chars would accept a minus sign
  }
  int value = 0;
  const auto result =
      std::from_chars(text.data(), text.data() + text.size(), value);
  if (result.ec != std::errc{}) {
    return std::nullopt; // too big for an int
  }
  text.remove_prefix(static_cast<std::size_t>(result.ptr - text.data()));
  return value;
}

std::optional<Interval> take_interval(std::string_view& text) {
  const std::optional<int> n = take_number(text);
  if (!n || text.empty()) {
    return std::nullopt;
  }
  const char unit = text.front();
  text.remove_prefix(1);
  switch (unit) {
  case 'h':
    return Interval{.n = *n, .unit = Unit::hour};
  case 'd':
    return Interval{.n = *n, .unit = Unit::day};
  case 'w':
    return Interval{.n = *n, .unit = Unit::week};
  case 'm':
    return Interval{.n = *n, .unit = Unit::month};
  case 'y':
    return Interval{.n = *n, .unit = Unit::year};
  default:
    return std::nullopt;
  }
}

// 9:05 or 09:05.
std::optional<TimeOfDay> parse_time(std::string_view text, int last_hour) {
  const std::size_t colon = text.find(':');
  if (colon < 1 || colon > 2 || text.size() != colon + 3) {
    return std::nullopt;
  }
  std::string_view hour_text = text.substr(0, colon);
  std::string_view minute_text = text.substr(colon + 1);
  const std::optional<int> hour = take_number(hour_text);
  const std::optional<int> minute = take_number(minute_text);
  if (!hour || !minute || !hour_text.empty() || !minute_text.empty() ||
      *hour > last_hour || *minute > 59) {
    return std::nullopt;
  }
  return TimeOfDay{.hour = *hour, .minute = *minute};
}

// +1w, ++1w, .+1w or .+1d/3d.
std::optional<Repeater> parse_repeater(std::string_view text) {
  Repeater repeater;
  if (take(text, ".+")) {
    repeater.kind = Repeater::Kind::restart;
  } else if (take(text, "++")) {
    repeater.kind = Repeater::Kind::catch_up;
  } else if (!take(text, "+")) {
    return std::nullopt;
  }
  const std::optional<Interval> every = take_interval(text);
  if (!every) {
    return std::nullopt;
  }
  repeater.every = *every;
  if (take(text, "/")) {
    repeater.at_most = take_interval(text);
    if (!repeater.at_most) {
      return std::nullopt;
    }
  }
  return text.empty() ? std::optional(repeater) : std::nullopt;
}

// -3d or --3d.
std::optional<Delay> parse_delay(std::string_view text) {
  if (!take(text, "-")) {
    return std::nullopt;
  }
  const bool first_only = take(text, "-");
  const std::optional<Interval> by = take_interval(text);
  if (!by || !text.empty()) {
    return std::nullopt;
  }
  return Delay{.by = *by, .first_only = first_only};
}

// Whether a word can belong to a weekday, which Emacs writes in the user's
// language: Tue, mar., or two words like Th 3. Words that look like a time,
// repeater or delay can't, even malformed, so mistakes in those are noticed.
bool is_weekday(std::string_view word) {
  const bool like_time = is_digit(word.front()) && word.find(':') != word.npos;
  return !like_time && word.front() != '.' &&
         word.find_first_of("+-<>[]\t\r\n") == word.npos;
}

std::vector<std::string_view> split_words(std::string_view text) {
  std::vector<std::string_view> words;
  while (!text.empty()) {
    const std::string_view word = text.substr(0, text.find(' '));
    if (!word.empty()) {
      words.push_back(word);
    }
    text.remove_prefix(std::min(word.size() + 1, text.size()));
  }
  return words;
}

std::string to_text(TimeOfDay time) {
  const auto two_digits = [](int n) {
    return (n < 10 ? "0" : "") + std::to_string(n);
  };
  return two_digits(time.hour) + ':' + two_digits(time.minute);
}

std::string to_text(Interval interval) {
  constexpr std::string_view letters = "hdwmy"; // in the order of Unit
  return std::to_string(interval.n) +
         letters[static_cast<std::size_t>(interval.unit)];
}

std::string to_text(const Repeater& repeater) {
  std::string text;
  switch (repeater.kind) {
  case Repeater::Kind::cumulate:
    text = "+";
    break;
  case Repeater::Kind::catch_up:
    text = "++";
    break;
  case Repeater::Kind::restart:
    text = ".+";
    break;
  }
  text += to_text(repeater.every);
  if (repeater.at_most) {
    text += '/' + to_text(*repeater.at_most);
  }
  return text;
}

} // namespace

std::optional<Timestamp> Timestamp::parse(std::string_view text) {
  const bool active = text.starts_with('<') && text.ends_with('>');
  const bool inactive = text.starts_with('[') && text.ends_with(']');
  if (!active && !inactive) {
    return std::nullopt;
  }
  const std::string_view inside = text.substr(1, text.size() - 2);
  const std::vector<std::string_view> words = split_words(inside);
  if (words.empty() || inside.starts_with(' ')) {
    return std::nullopt;
  }
  const std::optional<Date> date = Date::parse(words.front());
  if (!date) {
    return std::nullopt;
  }
  Timestamp result{.date = *date, .active = active};

  // In order: weekday, time, then the repeater and the delay either way
  // round. All are optional.
  auto word = words.begin() + 1;
  for (int i = 0; i < 2 && word != words.end() && is_weekday(*word); ++i) {
    ++word;
  }
  if (word != words.end() && is_digit(word->front())) {
    const std::size_t dash = word->find('-');
    result.time = parse_time(word->substr(0, dash), 23);
    if (!result.time) {
      return std::nullopt;
    }
    if (dash != word->npos) {
      result.end_time = parse_time(word->substr(dash + 1), 29);
      if (!result.end_time) {
        return std::nullopt;
      }
    }
    ++word;
  }
  for (; word != words.end(); ++word) {
    const std::optional<Repeater> repeater = parse_repeater(*word);
    const std::optional<Delay> delay = parse_delay(*word);
    if (repeater && !result.repeater) {
      result.repeater = repeater;
    } else if (delay && !result.delay) {
      result.delay = delay;
    } else {
      return std::nullopt; // neither, or a second one
    }
  }
  return result;
}

WeekdayWords weekday_words(std::string_view text) {
  const std::vector<std::string_view> all =
      split_words(text.substr(1, text.size() - 2));
  // Those that parse() skips, after the day.
  std::vector<std::string_view> words;
  for (std::size_t i = 1; i < all.size() && i < 3 && is_weekday(all[i]); ++i) {
    words.push_back(all[i]);
  }
  if (words.empty()) {
    return {};
  }
  constexpr std::array<std::string_view, 7> english{"Mon", "Tue", "Wed", "Thu",
                                                    "Fri", "Sat", "Sun"};
  if (std::ranges::find(english, words.front()) != english.end()) {
    return {.extra = words.size() == 2 ? words.back() : ""};
  }
  // Both words, with what's between them.
  const auto begin =
      static_cast<std::size_t>(words.front().data() - text.data());
  const auto end = static_cast<std::size_t>(words.back().data() - text.data()) +
                   words.back().size();
  const std::string_view both = text.substr(begin, end - begin);
  if (words.size() == 1 || std::ranges::all_of(words.back(), is_digit)) {
    return {.unknown = both};
  }
  return {.extra = both};
}

std::string Timestamp::text() const {
  std::string result = active ? "<" : "[";
  result += date.text() + ' ' + std::string(date.weekday());
  if (time) {
    result += ' ' + to_text(*time);
    if (end_time) {
      result += '-' + to_text(*end_time);
    }
  }
  if (repeater) {
    result += ' ' + to_text(*repeater);
  }
  if (delay) {
    result += (delay->first_only ? " --" : " -") + to_text(delay->by);
  }
  return result + (active ? '>' : ']');
}

} // namespace jumpring
