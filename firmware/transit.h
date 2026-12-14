#pragma once

#include "settings.h"

constexpr size_t STOP_COUNT = sizeof(STOPS) / sizeof(STOPS[0]);
static_assert(STOP_COUNT >= 1 && STOP_COUNT <= 4, "Configure 1 to 4 stops.");

struct StopDepartures {
  std::vector<Departure> rows;
  bool available = false;
};

void initTimetables();
bool hasTimetable();
time_t latestTimetable();
void loadDepartures(bool connected, int rows, StopDepartures (&departures)[STOP_COUNT]);
