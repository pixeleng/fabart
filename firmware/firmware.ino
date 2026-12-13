#include <WiFi.h>
#include "board_display.h"
#include "transit.h"
#include "wifi_connection.h"

static_assert(REFRESH_SECONDS >= 60 && REFRESH_SECONDS <= 86400);

void setup() {
  Serial.begin(115200);
  initDisplay();
  initTimetables();
  WiFi.persistent(false);
  beginWifiScan();
}

void loop() {
  static bool firstFrame = true;
  static WifiState drawnWifi = WifiState::Offline;
  static bool drawnClockReady = false;
  static unsigned long lastDraw = 0;
  constexpr unsigned long refreshMs = REFRESH_SECONDS * 1000UL;

  if (!firstFrame) {
    updateWifi();
  }
  const bool clockReady = time(nullptr) >= CLOCK_SET;
  const auto visibleWifi = wifiState == WifiState::Scanning ? WifiState::Offline : wifiState;
  if (firstFrame || visibleWifi != drawnWifi || clockReady != drawnClockReady ||
      millis() - lastDraw >= refreshMs) {
    lastDraw = millis();
    drawnWifi = visibleWifi;
    drawnClockReady = clockReady;
    refreshBoard(!firstFrame && wifiState == WifiState::Connected);
    firstFrame = false;
    return;
  }
  sleepBetweenRefreshes(lastDraw, refreshMs);
}
