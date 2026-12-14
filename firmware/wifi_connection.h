#pragma once

#include <Arduino.h>

constexpr unsigned long WIFI_ATTEMPT_MS = 10000;
constexpr unsigned long WIFI_RETRY_MS = 60000;
enum class WifiState { Offline, Scanning, Connecting, Connected };
extern WifiState wifiState;

void beginWifiScan();
void stopWifi();
void updateWifi();
extern unsigned long wifiStateSince;
