#pragma once

#include <time.h>

constexpr time_t CLOCK_SET = 1704067200;  // SNTP must replace the boot-time epoch.

void initDisplay();
void refreshBoard(bool connected);
