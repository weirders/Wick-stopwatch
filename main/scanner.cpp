#include "scanner.h"

#include <esp_partition.h>
#include <ctype.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/queue.h>
#include <string.h>
#include <time.h>

#include <atomic>

#include "input.h"
#include "keyboard.h"
#include "platform.h"
#include "usb_drive.h"

static constexpr size_t kLogFrom = 0x200000;       // in the partition "assets". Before that are the messages of the timers
static constexpr uint32_t kFollowPauseMs = 150;    // between two looks at one channel, while walking towards a network
static constexpr uint32_t kDevicesMs = 350;        // so long it hears the devices on each channel, between two looks at the networks
static constexpr uint32_t kDwellMs = 110;          // networks call every 102 ms
static constexpr int kLastChannel = 13;            // in Europe

static struct : LogFlash {
  const esp_partition_t* part = nullptr;
  bool find() {
    if (!part) part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "assets");
    return part && part->size > kLogFrom;
  }
  size_t size() const override { return (part->size - kLogFrom) / kSector * kSector; }
  bool read(size_t at, void* to, size_t n) override { return esp_partition_read(part, kLogFrom + at, to, n) == ESP_OK; }
  bool write(size_t at, const void* from, size_t n) override { return esp_partition_write(part, kLogFrom + at, from, n) == ESP_OK; }
  bool erase(size_t at) override { return esp_partition_erase_range(part, kLogFrom + at, kSector) == ESP_OK; }
} flash;

static Spotter theSpotter;
static SpotLog theLog(flash);
static std::mutex logMutex;
static QueueHandle_t toLog;
static QueueHandle_t devices;
static std::atomic<bool> on{false}, wifiSeen{false}, ready{false}, busy{false};
static std::atomic<uint32_t> follow{0};            // a Wi-Fi channel, 0: all of them
static std::atomic<bool> followDevice{false};       // it is a device on that channel, not a network

static void heardBluetooth(const uint8_t mac[6], bool fixed, int8_t rssi, const uint8_t* data, size_t n) {
  Sight s;
  memcpy(s.mac, mac, 6);
  s.lasting = fixed, s.rssi = rssi;
  if (!readAdvert(data, n, s)) return;
  addMaker(s);
  theSpotter.heard(s, plat::ms());
}

// What access points add to their calls for the makers of their parts. It comes before the list of the scan does, so it is kept
// until then. Drones that follow the European rules may say who they are here too.
struct Extra {
  uint8_t mac[6] = {};
  WifiFacts facts;
};
static std::vector<Extra> extras;  // of this look
static std::mutex extrasMutex;

static void readWps(const uint8_t* d, size_t n, WifiFacts& f) {
  std::string maker, model;
  for (size_t at = 0; at + 4 <= n;) {
    const int type = d[at] << 8 | d[at + 1];
    const size_t size = d[at + 2] << 8 | d[at + 3];
    at += 4;
    if (size > n - at) break;
    std::string text;
    for (size_t i = 0; i < size && d[at + i]; i++) text += d[at + i] >= 32 && d[at + i] < 127 ? (char)d[at + i] : '?';
    if (type == 0x1021) maker = text;
    if (type == 0x1023) model = text;
    if (type == 0x1011 && model.empty()) model = text;
    at += size;
  }
  if (!maker.empty() && model.find(maker) == std::string::npos) model = maker + " " + model;
  if (model.size() > 2) strlcpy(f.model, model.c_str(), sizeof f.model);
}

static void heardVendor(void*, wifi_vendor_ie_type_t type, const uint8_t mac[6], const vendor_ie_data_t* ie, int rssi) {
  if (!on || (type != WIFI_VND_IE_TYPE_BEACON && type != WIFI_VND_IE_TYPE_PROBE_RESP) || ie->length < 4) return;
  const uint32_t maker = ie->vendor_oui[0] << 16 | ie->vendor_oui[1] << 8 | ie->vendor_oui[2];
  if (maker == 0xFA0BBC) {
    Sight s;
    memcpy(s.mac, mac, 6);
    s.rssi = rssi;
    if (ie->length >= 5 && ie->vendor_oui_type == 0x0D && readDroneBeacon(ie->payload, ie->length - 4, s)) theSpotter.heard(s, plat::ms());
    return;
  }
  std::lock_guard l(extrasMutex);
  Extra* e = nullptr;
  for (auto& x : extras)
    if (!memcmp(x.mac, mac, 6)) e = &x;
  if (!e) {
    if (extras.size() >= 100) return;
    e = &extras.emplace_back();
    memcpy(e->mac, mac, 6);
  }
  if (maker == 0x0050F2) {  // Microsoft's number, which everybody uses
    if (ie->vendor_oui_type == 4) readWps(ie->payload, ie->length - 4, e->facts);
    return;
  }
  if (maker == 0x506F9A) return;  // of the Wi-Fi Alliance, says nothing either
  for (uint32_t& m : e->facts.makers) {
    if (m == maker) return;
    if (!m) return void(m = maker);
  }
}

// Devices that are on a Wi-Fi network, seen by the envelope of what they send: the first 24 bytes, with the addresses. What is
// inside is not looked at. Made-up addresses are left out, because those belong to people's phones.
static std::atomic<uint8_t> channelNow{0};
static void heardDevice(void* data, wifi_promiscuous_pkt_type_t type) {
  const auto* p = (const wifi_promiscuous_pkt_t*)data;
  const uint8_t* d = p->payload;
  if (!on || type != WIFI_PKT_DATA || p->rx_ctrl.sig_len < 24 || p->rx_ctrl.rx_state) return;
  if ((d[0] & 0x0C) != 0x08 || (d[1] & 3) != 1) return;  // only from a device to its router
  if (d[10] & 3) return;
  Sight s;
  s.kind = Spot::Station;
  memcpy(s.network, d + 4, 6);
  memcpy(s.mac, d + 10, 6);
  s.lasting = true;
  s.rssi = p->rx_ctrl.rssi, s.channel = p->rx_ctrl.channel ? p->rx_ctrl.channel : channelNow.load();
  static uint8_t last[6];  // a device that sends a lot sends many of these at once
  static uint32_t lastAt = 0;
  const uint32_t now = plat::ms();
  if (!memcmp(last, s.mac, 6) && now - lastAt < 100) return;
  memcpy(last, s.mac, 6), lastAt = now;
  if (xQueueSend(devices, &s, 0) != pdTRUE) return;
}

static void takeDevices() {
  for (Sight s; xQueueReceive(devices, &s, 0) == pdTRUE;) {
    addMaker(s);
    theSpotter.heard(s, plat::ms());
  }
}

static void hearDevices(uint8_t channel, uint32_t ms) {
  channelNow = channel;
  if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) return;
  for (uint32_t t = plat::ms(); on && ready && plat::ms() - t < ms;) plat::sleepMs(20), takeDevices();
}

static uint8_t lockOf(wifi_auth_mode_t m) {
  switch (m) {
    case WIFI_AUTH_OPEN: case WIFI_AUTH_OWE: return 1;
    case WIFI_AUTH_WEP: return 2;
    case WIFI_AUTH_WPA_PSK: return 3;
    case WIFI_AUTH_WPA2_PSK: case WIFI_AUTH_WPA_WPA2_PSK: return 4;
    case WIFI_AUTH_WPA3_PSK: case WIFI_AUTH_WPA2_WPA3_PSK: return 5;
    case WIFI_AUTH_ENTERPRISE: case WIFI_AUTH_WPA3_ENTERPRISE: case WIFI_AUTH_WPA2_WPA3_ENTERPRISE: return 6;
    default: return 0;
  }
}

// One look at the networks, only listening. False when it did not work.
static bool lookAtWifi(uint8_t channel) {
  {
    std::lock_guard l(extrasMutex);
    extras.clear();
  }
  wifi_scan_config_t c = {};
  c.show_hidden = true;
  c.scan_type = WIFI_SCAN_TYPE_PASSIVE;
  c.scan_time.passive = kDwellMs;
  c.channel = channel;
  const esp_err_t err = esp_wifi_scan_start(&c, true);
  if (err != ESP_OK) {
    static uint32_t saidAt = 0;
    if (plat::ms() - saidAt > 10000) saidAt = plat::ms(), input::note("scan-wifi", err, 0);
    return false;
  }
  uint16_t n = 0;
  esp_wifi_scan_get_ap_num(&n);
  const uint32_t now = plat::ms();
  for (wifi_ap_record_t a; n && esp_wifi_scan_get_ap_record(&a) == ESP_OK; n--) {
    Sight s;
    s.kind = Spot::Wifi;
    memcpy(s.mac, a.bssid, 6);
    s.lasting = !(a.bssid[0] & 2);
    s.rssi = a.rssi, s.channel = a.primary, s.lock = lockOf(a.authmode);
    strlcpy(s.name, (const char*)a.ssid, sizeof s.name);
    {
      std::lock_guard l(extrasMutex);
      for (const auto& x : extras)
        if (!memcmp(x.mac, s.mac, 6)) s.wifi = x.facts;
    }
    s.wifi.ways = a.phy_11b | a.phy_11g << 1 | a.phy_11n << 2 | a.phy_11ax << 3;
    s.wifi.wps = a.wps, s.wifi.wide = a.second != WIFI_SECOND_CHAN_NONE;
    if (isupper((uint8_t)a.country.cc[0]) && isupper((uint8_t)a.country.cc[1])) memcpy(s.wifi.country, a.country.cc, 2);
    addMaker(s);
    theSpotter.heard(s, now);
  }
  esp_wifi_clear_ap_list();
  return true;
}

static void wifiTask() {
  for (;;) {
    busy = true;
    if (!on || !ready) {
      busy = false;
      wifiSeen = false;
      plat::sleepMs(100);
      continue;
    }
    const uint8_t one = follow;
    if ((!one || !followDevice) && lookAtWifi(one)) wifiSeen = true;
    if (one && !followDevice) {
      busy = false;
      plat::sleepMs(kFollowPauseMs);
      continue;
    }
    wifi_promiscuous_filter_t only = {.filter_mask = WIFI_PROMIS_FILTER_MASK_DATA};
    esp_wifi_set_promiscuous_filter(&only);
    esp_wifi_set_promiscuous_rx_cb(heardDevice);
    if (on && ready && esp_wifi_set_promiscuous(true) == ESP_OK) {
      if (one) {
        while (on && ready && follow == one && followDevice) hearDevices(one, 500);
      } else {
        for (int c = 1; c <= kLastChannel && on && ready && !follow; c++) hearDevices(c, kDevicesMs);
      }
      esp_wifi_set_promiscuous(false);
      takeDevices();
    } else {
      busy = false;
      plat::sleepMs(500);
    }
  }
}

static struct : ScanLink {
  void want(bool yes) override {
    if (yes && !toLog) {
      toLog = xQueueCreate(64, sizeof(SpotLog::Entry));
      devices = xQueueCreateWithCaps(32, sizeof(Sight), MALLOC_CAP_SPIRAM);
      theSpotter.log = [](const Found& f) {
        const time_t t = time(nullptr);
        const SpotLog::Entry e = SpotLog::entry(f, t > 1700000000 ? t : 0);
        if (toLog) xQueueSend(toLog, &e, 0);
      };
      plat::spawn("wifi-scan", 6144, wifiTask);
    }
    if (yes) esp_wifi_set_vendor_ie_cb(heardVendor, nullptr);
    ::follow = 0;
    on = yes;
    bluetoothListen(yes, heardBluetooth);
  }
  ScanState state() const override { return bluetoothListening(); }
  bool wifi() const override { return wifiSeen; }
  std::string why() const override { return bluetoothTrouble(); }
  void follow(const Found* f) override { followDevice = f && f->network[0] + f->network[1] + f->network[2] + f->network[3] + f->network[4] + f->network[5], ::follow = f ? f->channel : 0; }
  size_t logged() override {
    // While setup.py reads the log, this shows how it was.
    static size_t last = 0;
    if (std::unique_lock l(logMutex, std::try_to_lock); l && flash.find()) theLog.open(), last = theLog.count();
    return last;
  }
  size_t logRoom() override { return flash.find() ? theLog.room() : 0; }
  void clearLog() override {
    if (std::unique_lock l(logMutex, std::try_to_lock); l && flash.find()) theLog.clear();
  }
  void usbDrive() override { nextStartIsUsbDrive(); }
} theScanner;

Spotter& spotter() { return theSpotter; }
ScanLink& scanner() { return theScanner; }

void withLog(const std::function<void(SpotLog&)>& use) {
  std::lock_guard l(logMutex);
  if (flash.find()) use(theLog);
}

// A few at a time: the watch stands still for a moment while the flash is written.
void scannerWork() {
  if (!toLog || !flash.find()) return;
  std::unique_lock l(logMutex, std::try_to_lock);
  if (!l) return;
  SpotLog::Entry e;
  for (int i = 0; i < 4 && xQueueReceive(toLog, &e, 0) == pdTRUE; i++)
    if (!theLog.add(e)) plat::log("log: could not be written");
}

void scannerWifi(bool yes) {
  ready = yes;
  if (yes || !busy) return;
  esp_wifi_scan_stop();
  for (int i = 0; i < 30 && busy; i++) plat::sleepMs(10);  // so it does not change the channel under a new connection
}
