#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>

inline constexpr const char *COUNTRY_CODES[] = {
  "01", "AT", "AU", "BE", "BG", "BR", "CA", "CH", "CN", "CY", "CZ", "DE",
  "DK", "EE", "ES", "FI", "FR", "GB", "GR", "HK", "HR", "HU", "IE", "IN",
  "IS", "IT", "JP", "KR", "LI", "LT", "LU", "LV", "MT", "MX", "NL", "NO",
  "NZ", "PL", "PT", "RO", "SE", "SI", "SK", "TW", "US",
};

struct TimeZonePreset {
  uint8_t id;
  const char *label;
  const char *rule;
};

// Sorted by standard UTC offset. The IDs are stored in flash.
inline constexpr TimeZonePreset TIME_ZONES[] = {
  {7, "Los Angeles UTC-08:00/-07:00", "PST8PDT,M3.2.0,M11.1.0"},
  {6, "Denver UTC-07:00/-06:00", "MST7MDT,M3.2.0,M11.1.0"},
  {5, "Chicago UTC-06:00/-05:00", "CST6CDT,M3.2.0,M11.1.0"},
  {4, "New York UTC-05:00/-04:00", "EST5EDT,M3.2.0,M11.1.0"},
  {1, "UTC+00:00", "UTC0"},
  {2, "London / Dublin UTC+00:00/+01:00", "GMT0BST,M3.5.0/1,M10.5.0"},
  {0, "Mitteleuropa UTC+01:00/+02:00", "CET-1CEST,M3.5.0,M10.5.0/3"},
  {3, "Osteuropa UTC+02:00/+03:00", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
  {8, "Indien UTC+05:30", "IST-5:30"},
  {9, "China UTC+08:00", "CST-8"},
  {10, "Japan UTC+09:00", "JST-9"},
  {11, "Sydney UTC+10:00/+11:00", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
  {12, "Auckland UTC+12:00/+13:00", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
};

inline const TimeZonePreset *findTimeZone(uint8_t id) {
  return std::find_if(std::begin(TIME_ZONES), std::end(TIME_ZONES),
                      [id](const TimeZonePreset &zone) { return zone.id == id; });
}

inline constexpr uint32_t REFRESH_INTERVALS[] = {
  60, 120, 180, 300, 600, 900, 1800, 3600, 7200, 21600, 86400,
};
inline constexpr uint32_t FULL_REFRESH_INTERVALS[] = {
  0, 900, 1800, 3600, 7200, 21600, 86400,
};

inline uint32_t stepInterval(const uint32_t *begin, const uint32_t *end,
                             uint32_t current, int step) {
  if (step > 0) {
    const auto next = std::upper_bound(begin, end, current);
    return next == end ? *begin : *next;
  }
  const auto next = std::lower_bound(begin, end, current);
  return next == begin ? end[-1] : next[-1];
}

struct BoardSettings {
  uint32_t refreshSeconds = 60;
  uint32_t fullRefreshSeconds = 0;
  uint8_t country = 0;
  uint8_t timeZone = 0;
  uint8_t countdowns = 1;
  uint8_t walkingTime = 1;

  bool operator==(const BoardSettings &) const = default;

  bool valid() const {
    return refreshSeconds >= 60 && refreshSeconds <= 86400 &&
        fullRefreshSeconds <= UINT32_MAX / 1000UL &&
        country < std::size(COUNTRY_CODES) && findTimeZone(timeZone) != std::end(TIME_ZONES) &&
        countdowns <= 1 && walkingTime <= 1;
  }
};

extern BoardSettings boardSettings;
void loadBoardSettings();
