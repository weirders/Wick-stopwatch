#pragma once
#include <string>

#include "link.h"
#include "pc_link.h"

struct Config {
  std::string wifiSsid, wifiPassword;
  std::string haHost;  // empty: no Home Assistant. Tailnet name, tailnet IP or LAN IP
  int haPort = 8123;
  std::string haToken;
  std::string haLabel = "stopwatch";
  std::string haMe;  // the person who wears the watch, such as person.alex. No message when they move
  std::string tailscaleName = "stopwatch";
  std::string tailscaleAuthKey;  // empty: log in with the QR code on the screen
  bool tailscale = true;
  std::string timezone = "CET-1CEST,M3.5.0,M10.5.0/3";  // POSIX format
  std::string tileUrl;  // empty: PDOK in the Netherlands, OpenStreetMap elsewhere
  Endpoint hermes;          // the Webapp address of Hermes, without a host: no Hermes
  std::string hermesToken;
  std::string bridgeHost;  // the computer that runs bridge.py, empty: no Claude
  int bridgePort = 8765;
  std::string bridgeToken;

  KeyPress pcMute = {8 | 4, 0x0E};  // mutes the microphone in a call: Windows + Alt + K

  bool valid() const { return !wifiSsid.empty(); }
  bool hasHa() const { return !haHost.empty() && !haToken.empty(); }
  bool hasBridge() const { return !bridgeHost.empty() && !bridgeToken.empty(); }
  bool hasHermes() const { return !hermes.host.empty() && !hermesToken.empty(); }
  // Returns an error text, or "" when the JSON was accepted.
  std::string fromJson(const std::string& json);
};
