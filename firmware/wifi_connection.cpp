#include "wifi_connection.h"

#include <WiFi.h>
#include <esp_wifi.h>
#include "board_settings.h"
#include "settings.h"

WifiState wifiState = WifiState::Offline;
unsigned long wifiStateSince = 0;

void wifiConnected() {
  wifiState = WifiState::Connected;
  wifiStateSince = millis();
  configTzTime(findTimeZone(boardSettings.timeZone)->rule, "pool.ntp.org");
}

void beginWifiScan() {
  wifiStateSince = millis();
  if (!WIFI_SSID[0] || !WiFi.mode(WIFI_STA)) {
    return;
  }
  const auto countryError = esp_wifi_set_country_code(COUNTRY_CODES[boardSettings.country],
                                                       boardSettings.country == 0);
  if (countryError != ESP_OK) {
    Serial.printf("Wi-Fi country: %s\n", esp_err_to_name(countryError));
  }
  WiFi.setAutoReconnect(false);
  WiFi.scanNetworks(true, true, false, 120, 0, WIFI_SSID);
  wifiState = WifiState::Scanning;
}

void stopWifi() {
  if (WiFi.mode(WIFI_OFF)) {
    wifiState = WifiState::Offline;
    wifiStateSince = millis();
  }
}

void updateWifi() {
  if (wifiState == WifiState::Offline) {
    if (millis() - wifiStateSince >= WIFI_RETRY_MS) {
      beginWifiScan();
    }
    return;
  }
  if (wifiState == WifiState::Scanning) {
    const auto found = WiFi.scanComplete();
    if (found == WIFI_SCAN_RUNNING) {
      return;
    }
    WiFi.scanDelete();
    if (found > 0) {
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      wifiState = WifiState::Connecting;
      wifiStateSince = millis();
    } else {
      stopWifi();
    }
    return;
  }
  if (WiFi.status() == WL_CONNECTED) {
    if (wifiState != WifiState::Connected) {
      wifiConnected();
    }
    return;
  }
  if (wifiState == WifiState::Connected || millis() - wifiStateSince >= WIFI_ATTEMPT_MS) {
    stopWifi();
  }
}
