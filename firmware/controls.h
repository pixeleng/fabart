#pragma once

#include "clock_editor.h"
#include "board_settings.h"

extern ClockEditor clockEditor;
extern BoardSettings draftSettings;

void initControls();
bool setBoardTimeZone(uint8_t zone);
void openClockEditor(time_t now);
bool updateClockEditor(bool &keysIdle);
void sleepBetweenRefreshes(bool keysIdle, unsigned long lastDraw, unsigned long refreshMs);
