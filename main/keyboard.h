// Bluetooth: the watch as a keyboard, on ESP-IDF's own keyboard component and NimBLE, listening to what is nearby, and the
// link with the web app. One of these at a time: the page for the PC goes first, then Nearby.
#pragma once
#include "app_link.h"
#include "pc_link.h"
#include "spotter.h"

PcLink& keyboard();
void keyboardSleep();  // before full sleep: Bluetooth has to be off then
void keyboardMayStart(bool yes);  // not while the other connections start, because those need much memory for a moment
bool keyboardNeedsRoom();  // it cannot start as long as Wi-Fi runs too
void keyboardBattery(int percent);  // the computer shows it
void keyboardGiveUp();  // says so on the page
bool keyboardStuck();  // Bluetooth stopped answering while it was wanted. Only a restart of the watch helps then

// Every advertisement, on the task of NimBLE. fixed: the address belongs to that device for ever.
using BluetoothHeard = void (*)(const uint8_t mac[6], bool fixed, int8_t rssi, const uint8_t* data, size_t n);
void bluetoothListen(bool on, BluetoothHeard heard = nullptr);
ScanState bluetoothListening();
std::string bluetoothTrouble();  // with Failed

AppRadio& appRadio();
void appRadioFor(AppLink& link);  // who gets what comes in
