#include "board_display.h"
#include "transit.h"
#include "wifi_connection.h"

static_assert(REFRESH_SECONDS >= 60 && REFRESH_SECONDS <= 86400);

void setup() {
  Serial.begin(115200);
  initDisplay();
  initWifi();
  initTimetables();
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
  if (firstFrame || wifiState != drawnWifi || clockReady != drawnClockReady ||
      millis() - lastDraw >= refreshMs) {
    lastDraw = millis();
    drawnWifi = wifiState;
    drawnClockReady = clockReady;
    refreshBoard(!firstFrame && wifiState == WifiState::Connected);
    firstFrame = false;
    return;
  }
  delay(100);
}
