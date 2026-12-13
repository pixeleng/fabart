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
  const unsigned long started = millis();
  const bool clockReady = time(nullptr) >= CLOCK_SET;
  const bool connected = !firstFrame && wifiConnected();
  refreshBoard(connected);
  firstFrame = false;
  while (millis() - started < REFRESH_SECONDS * 1000UL) {
    if (time(nullptr) >= CLOCK_SET &&
        (!clockReady || (!connected && wifiConnected()))) {
      break;
    }
    delay(100);
  }
}
