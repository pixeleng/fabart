#pragma once

#include <chrono>
#include <time.h>

struct ClockEditor {
  enum Field {
    Day, Month, Year, Hour, Minute, Country, TimeZone, Refresh, FullRefresh, Countdowns, WalkingTime, Closed,
  };
  Field field = Closed;
  struct tm date{};
  const char *error = nullptr;
  bool timeEdited = false;
  bool openedForMissingTime = false;

  bool active() const { return field != Closed; }

  void open(time_t seed, bool missingTime = false) {
    if (seed > 0) {
      localtime_r(&seed, &date);
    } else {
      date = {};
      strptime(__DATE__, "%b %d %Y", &date);
      date.tm_hour = 12;
    }
    date.tm_sec = 0;
    field = Day;
    error = nullptr;
    timeEdited = false;
    openedForMissingTime = missingTime;
  }

  void nextField() {
    field = field == WalkingTime ? Day : static_cast<Field>(field + 1);
  }

  void adjust(int step) {
    using namespace std::chrono;
    const auto daysInMonth = [&] {
      return int(unsigned((year{date.tm_year + 1900} /
                           month{unsigned(date.tm_mon + 1)} / last).day()));
    };
    const auto wrap = [step](int value, int lo, int hi) {
      const int next = value + step;
      return next < lo ? hi : next > hi ? lo : next;
    };
    switch (field) {
      case Year: date.tm_year = wrap(date.tm_year, 124, 199); break;
      case Month: date.tm_mon = wrap(date.tm_mon, 0, 11); break;
      case Day: date.tm_mday = wrap(date.tm_mday, 1, daysInMonth()); break;
      case Hour: date.tm_hour = wrap(date.tm_hour, 0, 23); break;
      case Minute: date.tm_min = wrap(date.tm_min, 0, 59); break;
      default: return;
    }
    if (date.tm_mday > daysInMonth()) {
      date.tm_mday = daysInMonth();
    }
    timeEdited = true;
  }

  time_t timestamp() const {
    struct tm local = date;
    local.tm_isdst = -1;
    const time_t result = mktime(&local);
    // mktime may normalize a local time that falls inside a DST gap.
    if (local.tm_year != date.tm_year || local.tm_mon != date.tm_mon ||
        local.tm_mday != date.tm_mday || local.tm_hour != date.tm_hour ||
        local.tm_min != date.tm_min) {
      return -1;
    }
    return result;
  }
};
