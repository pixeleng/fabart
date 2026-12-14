#include <WiFi.h>
#include "board_display.h"
#include "controls.h"
#include "transit.h"
#include "wifi_connection.h"

void setup() {
  Serial.begin(115200);
  loadBoardSettings();
  setBoardTimeZone(boardSettings.timeZone);
  initControls();
  initDisplay();
  initTimetables();
  WiFi.persistent(false);
  beginWifiScan();
}

void loop() {
  static bool firstFrame = true;
  static bool drewClockEditor = false;
  static WifiState drawnWifi = WifiState::Offline;
  static bool drawnClockReady = false;
  static unsigned long lastDraw = 0;

  if (!firstFrame) {
    updateWifi();
  }
  static time_t lastMinute = 0;
  const auto now = time(nullptr);
  const bool minuteChanged = clockEditor.active() && !clockEditor.timeEdited &&
      now >= CLOCK_SET && now / 60 != lastMinute;
  if (minuteChanged) {
    lastMinute = now / 60;
    localtime_r(&now, &clockEditor.date);
    clockEditor.date.tm_sec = 0;
  }
  const bool planAvailable = hasTimetable();
  const bool openForMissingTime = planAvailable && now < CLOCK_SET &&
      !clockEditor.active();
  const bool closeAfterSync = now >= CLOCK_SET && clockEditor.active() &&
      clockEditor.openedForMissingTime && !clockEditor.timeEdited && draftSettings == boardSettings;
  if (openForMissingTime) {
    openClockEditor(now);
  } else if (closeAfterSync) {
    clockEditor.field = ClockEditor::Closed;
  }
  bool keysIdle;
  const bool edited = updateClockEditor(keysIdle);
  const unsigned long refreshMs = boardSettings.refreshSeconds * 1000UL;
  const bool clockReady = time(nullptr) >= CLOCK_SET;
  const auto visibleWifi = wifiState == WifiState::Scanning ? WifiState::Offline : wifiState;
  if (firstFrame || edited || openForMissingTime || closeAfterSync || minuteChanged ||
      visibleWifi != drawnWifi || clockReady != drawnClockReady ||
      (!clockEditor.active() && millis() - lastDraw >= refreshMs)) {
    const bool settingsValuesOnly = drewClockEditor && clockEditor.active() &&
        visibleWifi == drawnWifi && clockReady == drawnClockReady;
    drewClockEditor = clockEditor.active();
    lastDraw = millis();
    drawnWifi = visibleWifi;
    drawnClockReady = clockReady;
    refreshBoard(!firstFrame && wifiState == WifiState::Connected, settingsValuesOnly);
    firstFrame = false;
    return;
  }
  sleepBetweenRefreshes(keysIdle, lastDraw, refreshMs);
}
