#include "config.h"

#include <ArduinoJson.h>

std::string Config::fromJson(const std::string& json) {
  JsonDocument d;
  if (deserializeJson(d, json)) return "not valid JSON";
  Config c;
  auto str = [&](const char* key, std::string& out) {
    if (d[key].is<const char*>()) out = d[key].as<const char*>();
  };
  str("wifi_ssid", c.wifiSsid);
  str("wifi_password", c.wifiPassword);
  str("ha_host", c.haHost);
  c.haPort = d["ha_port"] | c.haPort;
  str("ha_token", c.haToken);
  str("ha_label", c.haLabel);
  str("ha_me", c.haMe);
  str("tailscale_name", c.tailscaleName);
  str("tailscale_auth_key", c.tailscaleAuthKey);
  c.tailscale = d["tailscale"] | c.tailscale;
  str("timezone", c.timezone);
  str("tile_url", c.tileUrl);
  std::string url;
  str("hermes_url", url);
  if (!url.empty() && !c.hermes.parse(url)) return "hermes_url must look like https://my-server.my-tailnet.ts.net";
  str("hermes_token", c.hermesToken);
  str("bridge_host", c.bridgeHost);
  c.bridgePort = d["bridge_port"] | c.bridgePort;
  str("bridge_token", c.bridgeToken);
  std::string mute;
  str("pc_mute", mute);
  if (!mute.empty() && !parseKeys(mute, c.pcMute)) return "pc_mute must look like ctrl+shift+m";
  if (c.wifiSsid.empty()) return "wifi_ssid is required";
  *this = c;
  return "";
}
