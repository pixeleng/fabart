#pragma once

enum class WifiState { Offline, Connecting, Connected };
extern WifiState wifiState;

void initWifi();
void updateWifi();
