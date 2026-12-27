#include "settings.h"
#include "scanner.h"

#include <driver/usb_serial_jtag.h>
#include <driver/usb_serial_jtag_vfs.h>
#include <esp_rom_crc.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/base64.h>
#include <nvs.h>
#include <string.h>

#include <algorithm>

#include "screen_power.h"
#include "ui.h"
#include "updates.h"

static constexpr size_t kMaxSettings = 8000;

static void reply(const std::string& s) {
  std::string l = "\n" + s + "\n";
  usb_serial_jtag_write_bytes(l.data(), l.size(), pdMS_TO_TICKS(500));
}

bool loadSettings(Config& c) {
  nvs_handle_t h;
  if (nvs_open("remote", NVS_READONLY, &h) != ESP_OK) return false;
  size_t n = 0;
  std::string s;
  if (nvs_get_blob(h, "config", nullptr, &n) == ESP_OK && n <= kMaxSettings) {
    s.resize(n);
    if (nvs_get_blob(h, "config", s.data(), &n) != ESP_OK) s.clear();
  }
  nvs_close(h);
  return !s.empty() && c.fromJson(s).empty();
}

void loadScreen(ScreenSettings& s) {
  nvs_handle_t h;
  if (nvs_open("remote", NVS_READONLY, &h) != ESP_OK) return;
  uint8_t v;
  if (nvs_get_u8(h, "screen", &v) == ESP_OK) s.onPlugged = v & 1, s.onBattery = v & 2, s.moves = !(v & 4), s.awake = v & 8, s.app = v & 16;
  if (nvs_get_u8(h, "level", &v) == ESP_OK) s.level = std::clamp<int>(v, ScreenPower::kMinLevel, ScreenPower::kMaxLevel);
  if (nvs_get_u8(h, "volume", &v) == ESP_OK) s.volume = std::clamp<int>(v, 0, 100);
  if (nvs_get_u8(h, "remind", &v) == ESP_OK) s.remind = std::min<int>(v, 60);
  if (nvs_get_u8(h, "knife", &v) == ESP_OK) s.knifeAngle = std::clamp<int>(v & 127, Knife::kMin, Knife::kMax), s.knifeBuzz = !(v & 128);
  nvs_close(h);
}

void saveScreen(const ScreenSettings& s) {
  nvs_handle_t h;
  if (nvs_open("remote", NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_u8(h, "screen", (s.onPlugged ? 1 : 0) | (s.onBattery ? 2 : 0) | (s.moves ? 0 : 4) | (s.awake ? 8 : 0) | (s.app ? 16 : 0));
  nvs_set_u8(h, "level", s.level);
  nvs_set_u8(h, "volume", s.volume);
  nvs_set_u8(h, "remind", s.remind);
  nvs_set_u8(h, "knife", s.knifeAngle | (s.knifeBuzz ? 0 : 128));
  nvs_commit(h);
  nvs_close(h);
}

void saveNap(const Stopwatch::Save* s) {
  nvs_handle_t h;
  if (nvs_open("remote", NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_blob(h, "nap", s, sizeof *s);
  nvs_commit(h);
  nvs_close(h);
}

bool takeNap(Stopwatch::Save& s) {
  nvs_handle_t h;
  if (nvs_open("remote", NVS_READWRITE, &h) != ESP_OK) return false;
  size_t n = sizeof s;
  const esp_err_t e = nvs_get_blob(h, "nap", &s, &n);
  if (e != ESP_ERR_NVS_NOT_FOUND) {
    nvs_erase_key(h, "nap");
    nvs_commit(h);
  }
  nvs_close(h);
  return e == ESP_OK && n == sizeof s;
}

// The same for everything of a fixed size.
static bool loadBlob(const char* key, void* to, size_t size) {
  nvs_handle_t h;
  if (nvs_open("remote", NVS_READONLY, &h) != ESP_OK) return false;
  size_t n = size;
  const bool ok = nvs_get_blob(h, key, to, &n) == ESP_OK && n == size;
  nvs_close(h);
  return ok;
}

static void saveBlob(const char* key, const void* from, size_t size) {
  nvs_handle_t h;
  if (nvs_open("remote", NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_blob(h, key, from, size);
  nvs_commit(h);
  nvs_close(h);
}

bool loadTimers(Timers::Save& s) { return loadBlob("timers", &s, sizeof s); }
void saveTimers(const Timers::Save& s) { saveBlob("timers", &s, sizeof s); }

bool loadApp(AppLink::Save& s) { return loadBlob("app", &s, sizeof s); }
void saveApp(const AppLink::Save& s) { saveBlob("app", &s, sizeof s); }
bool loadAlarms(Alarms::Save& s) { return loadBlob("alarms", &s, sizeof s); }
void saveAlarms(const Alarms::Save& s) { saveBlob("alarms", &s, sizeof s); }
bool loadReminder(Reminder::Save& s) { return loadBlob("remind6", &s, sizeof s); }
void saveReminder(const Reminder::Save& s) { saveBlob("remind6", &s, sizeof s); }

std::string loadPages() {
  char b[32] = {};
  return loadBlob("pages", b, sizeof b) ? std::string(b, strnlen(b, sizeof b)) : "";
}
void savePages(const std::string& s) {
  char b[32] = {};
  s.copy(b, sizeof b - 1);
  saveBlob("pages", b, sizeof b);
}

bool loadWifi(WifiJoiner::Save& s) { return loadBlob("wifi", &s, sizeof s); }
void saveWifi(const WifiJoiner::Save& s) { saveBlob("wifi", &s, sizeof s); }

bool loadPet(PetSave& s) { return loadBlob("pet", &s, sizeof s); }
void savePet(const PetSave& s) { saveBlob("pet", &s, sizeof s); }

bool loadScanning() {
  uint8_t v;
  return loadBlob("scanning", &v, 1) && v;
}
void saveScanning(bool on) {
  const uint8_t v = on;
  saveBlob("scanning", &v, 1);
}
bool loadSafari(Safari::Save& s) { return loadBlob("safari", &s, sizeof s) && s.version == 1; }
void saveSafari(const Safari::Save& s) { saveBlob("safari", &s, sizeof s); }
bool loadLevel(Vec3& v) { return loadBlob("level3", &v, sizeof v); }
void saveLevel(const Vec3& v) { saveBlob("level3", &v, sizeof v); }
float loadShake() {
  float v;
  return loadBlob("shake", &v, sizeof v) && v > 0 ? v : 0;
}
void saveShake(float v) { saveBlob("shake", &v, sizeof v); }

bool loadUpdateKey(Updater::Key& k) { return loadBlob("updkey", k.data(), k.size()); }
void saveUpdateKey(const Updater::Key& k) { saveBlob("updkey", k.data(), k.size()); }

int loadUpdateTarget() {
  int8_t v;
  return loadBlob("updto", &v, sizeof v) ? v : -1;
}
void saveUpdateTarget(int subtype) {
  const int8_t v = subtype;
  saveBlob("updto", &v, sizeof v);
}

static void takeUpdateKey(const std::string& hex) {
  Updater::Key k;
  if (hex.size() != k.size() * 2 || hex.find_first_not_of("0123456789abcdef") != std::string::npos) return reply("UPDATEKEY ERROR");
  for (size_t i = 0; i < k.size(); i++) k[i] = strtoul(hex.substr(i * 2, 2).c_str(), nullptr, 16);
  setUpdateKey(k);
  reply("UPDATEKEY OK");
}

static void save(const std::string& json) {
  Config test;
  std::string err = json.size() > kMaxSettings ? "too long" : test.fromJson(json);
  nvs_handle_t h;
  if (err.empty()) {
    if (nvs_open("remote", NVS_READWRITE, &h) != ESP_OK) {
      err = "storage could not be opened";
    } else {
      if (nvs_set_blob(h, "config", json.data(), json.size()) != ESP_OK || nvs_commit(h) != ESP_OK) err = "storage is full";
      nvs_close(h);
    }
  }
  if (!err.empty()) return reply("SETUP ERROR " + err);
  reply("SETUP OK");
  vTaskDelay(pdMS_TO_TICKS(500));
  firmwareWorks();
  esp_restart();
}

// Gives the last recording to setup.py. Each line stands by itself, because log lines can come in between.
static void sendSound(const Sound* sound) {
  size_t size = 0;
  if (sound)
    for (auto& b : *sound) size += b.size();
  reply("SOUND SIZE " + std::to_string(size));
  if (!size) return;
  uint32_t crc = 0;
  for (auto& b : *sound) {
    crc = esp_rom_crc32_le(crc, (const uint8_t*)b.data(), b.size());
    for (size_t at = 0; at < b.size(); at += 600) {
      unsigned char line[820];
      size_t n = 0;
      if (mbedtls_base64_encode(line, sizeof line, &n, (const uint8_t*)b.data() + at, std::min<size_t>(600, b.size() - at))) return;
      std::string out = "\nSOUND " + std::string((char*)line, n) + "\n";
      if (usb_serial_jtag_write_bytes(out.data(), out.size(), pdMS_TO_TICKS(2000)) <= 0) return;  // nobody listens any more
    }
  }
  reply("SOUND END " + std::to_string(crc));
}

// The log of what was nearby, as a CSV file.
static void sendLog() {
  bool any = false;
  withLog([&](SpotLog& log) {
    any = true;
    const size_t size = log.prepare();
    reply("LOG SIZE " + std::to_string(size));
    uint32_t crc = 0;
    char part[600];
    for (size_t at = 0; at < size;) {
      const size_t got = log.readCsv(at, part, sizeof part);
      if (!got) return;
      crc = esp_rom_crc32_le(crc, (const uint8_t*)part, got);
      at += got;
      unsigned char line[820];
      size_t n = 0;
      if (mbedtls_base64_encode(line, sizeof line, &n, (const uint8_t*)part, got)) return;
      const std::string out = "\nLOG " + std::string((char*)line, n) + "\n";
      if (usb_serial_jtag_write_bytes(out.data(), out.size(), pdMS_TO_TICKS(2000)) <= 0) return;  // nobody listens any more
    }
    reply("LOG END " + std::to_string(crc));
  });
  if (!any) reply("LOG SIZE 0");
}

// The last touches, one per line, ready to be read by a person or replayed by the simulator.
static void sendTouches(const TouchLog& log) {
  int n = 0;
  bool open = true;
  log([&](const char* line) {
    std::string out = "\nTOUCH " + std::string(line) + "\n";
    n++;
    return open = usb_serial_jtag_write_bytes(out.data(), out.size(), pdMS_TO_TICKS(2000)) > 0;
  });
  if (open) reply("TOUCH END " + std::to_string(n));
}

static std::function<std::shared_ptr<const Sound>()> getSound;
static TouchLog getTouches;

void startSettingsPort(std::function<std::shared_ptr<const Sound>()> lastSound, TouchLog touches) {
  getSound = std::move(lastSound);
  getTouches = std::move(touches);
  usb_serial_jtag_driver_config_t cfg = {.tx_buffer_size = 1024, .rx_buffer_size = 4096};
  if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) return;
  usb_serial_jtag_vfs_use_driver();  // log lines and answers share one path
  xTaskCreate(
      [](void*) {
        std::string line;
        char buf[256];
        for (;;) {
          int n = usb_serial_jtag_read_bytes(buf, sizeof buf, pdMS_TO_TICKS(1000));
          for (int i = 0; i < n; i++) {
            if (buf[i] != '\n') {
              if (line.size() < kMaxSettings + 100) line += buf[i];
              continue;
            }
            if (line.rfind("SETUP? ", 0) == 0 || line == "SETUP?") reply("SETUP READY");
            else if (line == "SOUND?") sendSound(getSound().get());
            else if (line == "LOG?") sendLog();
            else if (line == "TOUCH?") sendTouches(getTouches);
            else if (line.rfind("UPDATEKEY ", 0) == 0) takeUpdateKey(line.substr(10));
            else if (line.rfind("SETUP ", 0) == 0) save(line.substr(6));
            line.clear();
          }
        }
      },
      "settings", 6144, nullptr, 3, nullptr);
}
