#pragma once

#include "clock_editor.h"

extern ClockEditor clockEditor;

void initControls();
void openClockEditor(time_t now);
bool updateClockEditor(bool &keysIdle);
void sleepBetweenRefreshes(bool keysIdle, unsigned long lastDraw, unsigned long refreshMs);
