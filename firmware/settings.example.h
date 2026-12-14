#pragma once

#include "departures.h"

constexpr char WIFI_SSID[] = "your-wifi";
constexpr char WIFI_PASSWORD[] = "your-password";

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
