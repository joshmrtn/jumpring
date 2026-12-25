#pragma once

#include "core/date.hpp"

#include <string>
#include <string_view>

namespace jumpring {

// The date that a flag's value stands for: 2027-01-04, or counted from `today`
// in days, weeks, months or years: +3d, +2w, +1m, +1y. Months and years roll
// over like Date::add_months().
//
// Throws JrError if it's neither, or after the year 9999. `flag` names the flag
// in the message.
Date date_value(std::string_view text, const Date& today,
                const std::string& flag);

} // namespace jumpring
