#include "wifi_connection.h"

#include <WiFi.h>
#include <esp_wifi.h>
#include "settings.h"

WifiState wifiState = WifiState::Connecting;

void initWifi() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
#ifdef WIFI_COUNTRY
  const auto countryError = esp_wifi_set_country_code(WIFI_COUNTRY, false);
  if (countryError != ESP_OK) {
    Serial.printf("Wi-Fi country: %s\n", esp_err_to_name(countryError));
  }
#endif
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  configTzTime(TIME_ZONE, "pool.ntp.org");
}

void updateWifi() {
  const auto status = WiFi.status();
  wifiState = status == WL_CONNECTED ? WifiState::Connected :
      status == WL_IDLE_STATUS ? WifiState::Connecting : WifiState::Offline;
}
