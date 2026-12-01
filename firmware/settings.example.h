#pragma once

#include "departures.h"

constexpr char WIFI_SSID[] = "your-wifi";
constexpr char WIFI_PASSWORD[] = "your-password";
// Use the board's country code for regional channels such as 12 and 13.
// #define WIFI_COUNTRY "DE"
constexpr char TIME_ZONE[] = "CET-1CEST,M3.5.0,M10.5.0/3";
constexpr unsigned REFRESH_SECONDS = 60;
constexpr bool SHOW_COUNTDOWNS = true;
// Transitous requires visible attribution. You probably cannot use this without credit elsewhere.
// #define HIDE_FOOTER
// Hide the stop header’s walking time while keeping the departure warning.
// #define HIDE_WALKING_TIME

// headsignRegex removes matching text from the destination.
// minimumWalkMinutes hides departures that are too close to catch.
constexpr Stop STOPS[] = {
  {
    .id = "de-DELFI_de:13003:750:1:2",
    .label = "Doberaner Platz",
    .walkMinutes = 4,
    .headsignRegex = R"(^Rostock(?:,\s*|\s+))",
  },
  {
    .id = "de-DELFI_de:09564:546:12:11",
    .label = "Widhalmstraße",
    .walkMinutes = 7,
    .minimumWalkMinutes = 3,
  },
};
