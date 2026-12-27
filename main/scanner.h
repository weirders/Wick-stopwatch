// Looks for trackers and networks nearby: Bluetooth by way of keyboard.cpp, Wi-Fi here. Keeps the log in the flash. Meanwhile
// main.cpp keeps the connection to Wi-Fi and Tailscale off.
#pragma once
#include "spot_log.h"
#include "spotter.h"

Spotter& spotter();
ScanLink& scanner();
void scannerWork();                   // from the main loop: writes the log
void scannerWifi(bool yes);           // Wi-Fi runs and is not connected, so it can look around
void withLog(const std::function<void(SpotLog&)>& use);  // nothing is added to it meanwhile
