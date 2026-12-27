#include "identify.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "ids_data.h"

// ---- The lists -------------------------------------------------------------------------------

static const char* nameAt(int i) {
  const char* p = kNames + kNameAt[i / kNameStep];
  for (int k = i % kNameStep; k > 0; k--) p += strlen(p) + 1;
  return p;
}
template <class T, size_t N>
static int place(const T (&list)[N], T value) {
  const T* p = std::lower_bound(list, list + N, value);
  return p != list + N && *p == value ? p - list : -1;
}
template <class T, size_t N, size_t M>
static int nameOf(const T (&list)[N], const uint16_t (&names)[M], T value) {
  static_assert(N == M);
  const int i = place(list, value);
  return i < 0 ? -1 : names[i];
}

static int makerNumber(uint32_t three) {
  int lo = 0, hi = std::size(kMaker24Name) - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    const uint8_t* p = kMaker24 + mid * 3;
    const uint32_t v = p[0] << 16 | p[1] << 8 | p[2];
    if (v == three) return kMaker24Name[mid];
    if (v < three) lo = mid + 1;
    else hi = mid - 1;
  }
  return -1;
}
// Some makers share the first three bytes and differ in what follows.
static int makerNumber(const uint8_t m[6]) {
  uint64_t all = 0;
  for (int i = 0; i < 6; i++) all = all << 8 | m[i];
  int i = nameOf(kMaker36, kMaker36Name, all >> 12);
  if (i < 0) i = nameOf(kMaker28, kMaker28Name, (uint32_t)(all >> 20));
  if (i < 0) i = makerNumber((uint32_t)(all >> 24));
  return i;
}
static const char* real(int i) {
  const char* s = i < 0 ? "" : nameAt(i);
  return strncmp(s, "IEEE Reg", 8) ? s : "";
}
const char* makerOf(const uint8_t mac[6]) { return real(makerNumber(mac)); }
const char* makerOf(uint32_t firstThree) { return real(makerNumber(firstThree)); }
const char* companyName(uint16_t company) { return real(nameOf(kCompany, kCompanyName, company)); }
static int companyNumber(uint16_t c) { return nameOf(kCompany, kCompanyName, c); }

static int bestNumber(const Sight& s) {
  if (s.company != Sight::kNoCompany)
    if (const int i = companyNumber(s.company); i >= 0) return i;
  return s.lasting ? makerNumber(s.mac) : -1;
}
const char* makerOf(const Sight& s) { return real(bestNumber(s)); }

const char* knownFor(const Sight& s) {
  const int i = bestNumber(s);
  return i < 0 ? "" : kHints[kNameHint[i]].says;
}

static void setLabel(Sight& s, const char* text) { snprintf(s.label, sizeof s.label, "%s", text); }

// ---- Reading a message -----------------------------------------------------------------------

struct Field { uint8_t type; const uint8_t* d; size_t n; };
template <class F>
static void fields(const uint8_t* p, size_t n, F each) {
  for (size_t at = 0; at + 1 < n;) {
    const size_t len = p[at++];
    if (!len || len > n - at) return;
    each(Field{p[at], p + at + 1, len - 1});
    at += len;
  }
}
static uint16_t le16(const uint8_t* d) { return d[0] | d[1] << 8; }
static uint16_t be16(const uint8_t* d) { return d[0] << 8 | d[1]; }

bool sameKind(const Advert& a, const Advert& b) {
  uint32_t h[2] = {2166136261u, 2166136261u};
  const Advert* both[] = {&a, &b};
  for (int i = 0; i < 2; i++)
    fields(both[i]->data, both[i]->n, [&](const Field& f) {
      auto add = [&](uint8_t v) { h[i] = (h[i] ^ v) * 16777619u; };
      add(f.type);
      if (f.type == 0xFF && f.n > 2) add(f.d[0]), add(f.d[1]), add(f.d[2]);
      if (f.type == 0x16 && f.n > 2) add(f.d[0]), add(f.d[1]), add(le16(f.d) == 0xFEAA ? f.d[2] : 0);
    });
  return h[0] == h[1];
}

static bool like(const char* p, const char* s) {  // * for anything, and [a-z]
  for (; *p; p++, s++) {
    if (*p == '*') {
      for (const char* t = s;; t++) {
        if (like(p + 1, t)) return true;
        if (!*t) return false;
      }
    }
    if (!*s) return false;
    if (*p == '?') continue;
    if (*p != '[') {
      if (*p != *s) return false;
      continue;
    }
    bool in = false;
    for (p++; *p && *p != ']'; p++)
      if (p[1] == '-' && p[2] && p[2] != ']') in |= *s >= *p && *s <= p[2], p += 2;
      else in |= *s == *p;
    if (!in || !*p) return false;
  }
  return !*s;
}

static const char* lookName(uint16_t look) {
  int k = nameOf(kLook, kLookName, look);
  if (k < 0) k = nameOf(kLook, kLookName, (uint16_t)(look & ~63));
  return look && k >= 0 ? nameAt(k) : "";
}
const char* callsItself(const Found& f) {
  const char* out = "";
  for (const Advert& a : f.seen)
    fields(a.data, a.n, [&](const Field& x) {
      if (x.type == 0x19 && x.n >= 2) out = lookName(le16(x.d));
    });
  return out;
}

struct Parts {  // of one message
  int company = -1;
  const uint8_t* maker = nullptr;
  size_t makerSize = 0;
  uint16_t services[14];
  uint8_t longs[2][16];      // the first byte first
  uint16_t withData[4];
  int nServices = 0, nLongs = 0, nWithData = 0;
};
static constexpr uint8_t kShortTail[] = {0, 0, 0x10, 0, 0x80, 0, 0, 0x80, 0x5F, 0x9B, 0x34, 0xFB};

static Parts partsOf(const uint8_t* p, size_t n) {
  Parts out;
  fields(p, n, [&](const Field& f) {
    if (f.type == 0xFF && f.n >= 2) out.company = le16(f.d), out.maker = f.d + 2, out.makerSize = f.n - 2;
    if (f.type == 2 || f.type == 3 || f.type == 0x14)
      for (size_t i = 0; i + 2 <= f.n && out.nServices < 14; i += 2) out.services[out.nServices++] = le16(f.d + i);
    if (f.type == 6 || f.type == 7 || f.type == 0x15 || f.type == 0x21)
      for (size_t i = 0; i + 16 <= f.n && out.nLongs < 2; i += 16) {
        uint8_t* to = out.longs[out.nLongs];
        std::reverse_copy(f.d + i, f.d + i + 16, to);
        if (!to[0] && !to[1] && !memcmp(to + 4, kShortTail, 12) && out.nServices < 14) out.services[out.nServices++] = be16(to + 2);
        else out.nLongs++;
      }
    if (f.type == 0x16 && f.n >= 2 && out.nWithData < 4) out.withData[out.nWithData++] = le16(f.d);
  });
  return out;
}

static bool fits(const IdRule& r, const Parts& a, const char* name) {
  if (r.company >= 0 && (a.company != r.company || a.makerSize < r.startSize || memcmp(a.maker, r.start, r.startSize))) return false;
  if (r.service >= 0 && std::find(a.services, a.services + a.nServices, r.service) == a.services + a.nServices &&
      std::find(a.withData, a.withData + a.nWithData, r.service) == a.withData + a.nWithData) return false;
  if (r.withData >= 0 && std::find(a.withData, a.withData + a.nWithData, r.withData) == a.withData + a.nWithData) return false;
  if (*r.full) {
    uint8_t want[16];
    auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'A' + 10; };
    for (int i = 0; i < 16; i++) want[i] = digit(r.full[2 * i]) << 4 | digit(r.full[2 * i + 1]);
    bool any = false;
    for (int i = 0; i < a.nLongs; i++) any |= !memcmp(a.longs[i], want, 16);
    if (!any) return false;
  }
  return !*r.pattern || (*name && like(r.pattern, name));
}

static const char* inList(const IdText* from, const IdText* to, int id) {
  const IdText* p = std::lower_bound(from, to, id, [](const IdText& t, int v) { return t.id < v; });
  return p != to && p->id == id ? p->text : nullptr;
}

static const char* homeKitKind(int k) {
  static const char* const names[] = {"", "device", "bridge", "fan", "garage door", "lamp", "lock", "socket", "switch", "thermostat", "sensor", "alarm system", "door", "window",
                                      "blinds", "button", "range extender", "camera", "doorbell", "air purifier", "heater", "air conditioner", "humidifier", "dehumidifier",
                                      "Apple TV", "HomePod", "speaker", "AirPort", "sprinkler", "tap", "shower", "TV", "remote", "router"};
  return names[k > 0 && k < (int)std::size(names) ? k : 1];
}
static const char* windowsKind(int k) {
  switch (k) {
    case 1: return "Xbox One";
    case 6: return "iPhone, linked with Windows";
    case 7: return "iPad, linked with Windows";
    case 8: return "Android, linked with Windows";
    case 9: return "Windows desktop PC";
    case 11: return "Windows phone";
    case 12: return "Linux computer";
    case 13: return "Windows IoT device";
    case 14: return "Surface Hub";
    case 15: return "Windows laptop";
    case 16: return "Windows tablet";
    default: return "Windows device";
  }
}
static const char* appleLabel(const uint8_t* m, size_t n) {
  const char* best = "Apple device";
  for (size_t at = 0; at + 2 <= n;) {  // several in one message
    const int type = m[at], size = m[at + 1];
    switch (type) {
      case 0x05: return "iPhone or Mac, AirDrop open";
      case 0x07: return "AirPods or Beats";
      case 0x09: return "AirPlay speaker or TV";
      case 0x0A: return "Plays over AirPlay";
      case 0x0B: return "Apple Watch, iPhone not near";
      case 0x0D: return "iPhone or iPad, in Wi-Fi settings";
      case 0x0E: return "iPhone, hotspot ready";
      case 0x0F: return "iPhone or iPad, sharing nearby";
      case 0x0C: case 0x10: best = "iPhone, iPad, Mac or Watch"; break;
      case 0x12: if (size < 25) best = "Find My device, owner near"; break;
    }
    at += 2 + size;
  }
  return best;
}

void identifyAdvert(const uint8_t* p, size_t n, Sight& s) {
  const Parts a = partsOf(p, n);
  fields(p, n, [&](const Field& f) {
    if (f.type != 0x16 || f.n < 3) return;
    const uint8_t* d = f.d + 2;
    const size_t size = f.n - 2;
    const char* what = nullptr;
    switch (le16(f.d)) {
      case 0xFCD2: s.kind = Spot::SmartHome, setLabel(s, "BTHome sensor"); break;
      case 0x181A:
        if (size == 13 || size == 15) s.kind = Spot::SmartHome, setLabel(s, "Thermometer (ATC firmware)");
        break;
      case 0xFE95:
        if (size >= 4 && (what = inList(std::begin(kXiaomi), std::end(kXiaomi), le16(d + 2)))) s.kind = Spot::SmartHome, setLabel(s, what);
        break;
      case 0xFD3D:
        if ((what = inList(std::begin(kSwitchBot), std::end(kSwitchBot), d[0])) || (what = inList(std::begin(kSwitchBot), std::end(kSwitchBot), d[0] & 0x7F)))
          s.kind = Spot::SmartHome, snprintf(s.label, sizeof s.label, "SwitchBot %s", what);
        break;
      case 0xFEAA: s.kind = Spot::Beacon, setLabel(s, "Eddystone beacon"); break;
    }
  });
  if (s.label[0]) return;
  if (a.company == 0x004C && a.makerSize >= 11 && a.maker[0] == 6) {
    s.kind = Spot::SmartHome;
    snprintf(s.label, sizeof s.label, "HomeKit %s", homeKitKind(le16(a.maker + 9)));
    return;
  }
  for (const IdRule& r : kRules)
    if (fits(r, a, s.name)) {
      s.kind = r.kind;
      return setLabel(s, r.label);
    }
  if (s.kind == Spot::Beacon) return;
  if (a.company == 0x004C) return setLabel(s, appleLabel(a.maker, a.makerSize));
  if (a.company == 0x0006 && a.makerSize >= 2) {
    if (a.maker[0] == 1) return setLabel(s, windowsKind(a.maker[1] & 31));
    if (a.maker[0] == 3) return setLabel(s, "Ready to pair with Windows");
  }
  const int maker = bestNumber(s);
  if (maker >= 0 && kHints[kNameHint[maker]].kind == Spot::SmartHome) s.kind = Spot::SmartHome;
  if (s.company == Sight::kNoCompany)  // the brand has its own number for services
    for (int i = 0; i < a.nServices + a.nWithData && !s.label[0]; i++) {
      const uint16_t id = i < a.nServices ? a.services[i] : a.withData[i - a.nServices];
      const int k = id >= 0xFC00 ? nameOf(kService, kServiceName, id) : -1;
      if (k < 0) continue;
      setLabel(s, nameAt(k));
      const Spot kind = kHints[kNameHint[k]].kind;
      if (kind == Spot::SmartHome) s.kind = kind;
    }
}

// Names that devices give their own network. Only a hint, because anybody can choose any name.
struct NetName { const char* pattern; const char* label; bool home; };
static const NetName kNetNames[] = {
    {"Ziggo*", "Ziggo router", false}, {"KPN*", "KPN router", false}, {"H369A*", "KPN Experia Box", false}, {"Odido*", "Odido router", false}, {"TMNL-*", "T-Mobile or Odido router", false},
    {"FRITZ!Box*", "FRITZ!Box router", false}, {"eduroam", "Schools and universities", false}, {"govroam", "Dutch and Belgian government", false}, {"WiFi in de trein", "Train of NS", false},
    {"iPhone*", "Hotspot of an iPhone", false}, {"*'s iPhone", "Hotspot of an iPhone", false}, {"AndroidAP*", "Hotspot of an Android phone", false}, {"Galaxy *", "Hotspot of a Samsung phone", false},
    {"DIRECT-*", "Wi-Fi Direct: printer, TV or phone", false}, {"HP-Print-*", "HP printer", false}, {"HP-Setup*", "HP printer, not set up yet", false},
    {"shelly*", "Shelly, not on a network yet", true}, {"Shelly*", "Shelly, not on a network yet", true}, {"tasmota*", "Tasmota, waits for settings", true}, {"Tasmota*", "Tasmota, waits for settings", true},
    {"WLED*", "WLED lamp", true}, {"ESP_*", "ESP chip, often home-made", true}, {"ESP32*", "ESP chip, often home-made", true}, {"SmartLife-*", "Tuya device, waits for setup", true},
    {"HWE-*", "HomeWizard, waits for setup", true}, {"HW-*", "HomeWizard, waits for setup", true}, {"Ring-*", "Ring, waits for setup", true}, {"Ring Setup*", "Ring, waits for setup", true},
    {"Sonos_*", "Sonos, waits for setup", true}, {"Chromecast*", "Chromecast, waits for setup", true}, {"TP-Link_Smart*", "TP-Link plug or lamp, waits for setup", true},
    {"Tapo_*", "Tapo, waits for setup", true}, {"SEDG-*", "SolarEdge inverter", true}, {"GoPro*", "GoPro camera", false}, {"DJI*", "DJI", false},
};

void addMaker(Sight& s) {
  if (s.kind == Spot::Wifi) {
    for (const NetName& x : kNetNames)
      if (like(x.pattern, s.name)) {
        setLabel(s, x.label);
        if (x.home) s.kind = Spot::SmartHome;
        break;
      }
  }
  if (!s.lasting || (s.kind != Spot::Bluetooth && s.kind != Spot::Wifi && s.kind != Spot::Station)) return;
  const int maker = makerNumber(s.mac);
  if (maker < 0) return;
  const Spot kind = kHints[kNameHint[maker]].kind;
  if (kind != Spot::Bluetooth) s.kind = kind;
}

// ---- Telling about it ------------------------------------------------------------------------

struct Says {
  std::vector<Fact>& out;
  void add(const char* what, const std::string& says) {
    if (says.empty()) return;
    for (auto& f : out)
      if (f.what[0] && !strcmp(f.what, what)) {
        if (("\n" + f.says + "\n").find("\n" + says + "\n") == std::string::npos) f.says += "\n" + says;
        return;
      }
    out.push_back({what, says});
  }
  __attribute__((format(printf, 3, 4))) void say(const char* what, const char* format, ...) {
    char b[160];
    va_list l;
    va_start(l, format);
    vsnprintf(b, sizeof b, format, l);
    va_end(l);
    add(what, b);
  }
};

static std::string shown(const uint8_t* d, size_t n) {
  std::string s;
  char b[4];
  for (size_t i = 0; i < n; i++) snprintf(b, sizeof b, "%02X", d[i]), s += (i && i % 4 == 0 ? " " : ""), s += b;
  return s;
}
static std::string spelled(const uint8_t* m) {
  char b[20];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return b;
}
static std::string span(uint32_t ms) {
  const unsigned s = ms / 1000;
  return s < 90 ? std::to_string(s) + " s" : s < 5400 ? std::to_string((s + 30) / 60) + " min" : std::to_string(s / 3600) + " h " + std::to_string(s / 60 % 60) + " min";
}

struct Value { uint8_t id, size; bool minus; float factor; const char* what; const char* unit; };  // of BTHome, https://bthome.io/format
static const Value kValues[] = {
    {0x00, 1, false, 1, "", ""}, {0x01, 1, false, 1, "Battery", "%"}, {0x02, 2, true, 0.01f, "Temperature", " °C"}, {0x03, 2, false, 0.01f, "Humidity", "%"}, {0x04, 3, false, 0.01f, "Air pressure", " mbar"},
    {0x05, 3, false, 0.01f, "Light", " lux"}, {0x06, 2, false, 0.01f, "Weight", " kg"}, {0x07, 2, false, 0.01f, "Weight", " lb"}, {0x08, 2, true, 0.01f, "Dew point", " °C"}, {0x09, 1, false, 1, "Count", ""},
    {0x0A, 3, false, 0.001f, "Energy", " kWh"}, {0x0B, 3, false, 0.01f, "Power", " W"}, {0x0C, 2, false, 0.001f, "Voltage", " V"}, {0x0D, 2, false, 1, "Fine dust 2.5", " ug/m3"}, {0x0E, 2, false, 1, "Fine dust 10", " ug/m3"},
    {0x0F, 1, false, 1, "On", nullptr}, {0x10, 1, false, 1, "Power on", nullptr}, {0x11, 1, false, 1, "Open", nullptr}, {0x12, 2, false, 1, "CO2", " ppm"}, {0x13, 2, false, 1, "Vapours", " ug/m3"},
    {0x14, 2, false, 0.01f, "Moisture", "%"}, {0x15, 1, false, 1, "Battery low", nullptr}, {0x16, 1, false, 1, "Charging", nullptr}, {0x17, 1, false, 1, "Carbon monoxide", nullptr}, {0x18, 1, false, 1, "Cold", nullptr},
    {0x19, 1, false, 1, "Connected", nullptr}, {0x1A, 1, false, 1, "Door open", nullptr}, {0x1B, 1, false, 1, "Garage door open", nullptr}, {0x1C, 1, false, 1, "Gas", nullptr}, {0x1D, 1, false, 1, "Hot", nullptr},
    {0x1E, 1, false, 1, "Light", nullptr}, {0x1F, 1, false, 1, "Unlocked", nullptr}, {0x20, 1, false, 1, "Wet", nullptr}, {0x21, 1, false, 1, "Motion", nullptr}, {0x22, 1, false, 1, "Moving", nullptr},
    {0x23, 1, false, 1, "Occupied", nullptr}, {0x24, 1, false, 1, "Plugged in", nullptr}, {0x25, 1, false, 1, "Somebody home", nullptr}, {0x26, 1, false, 1, "Problem", nullptr}, {0x27, 1, false, 1, "Running", nullptr},
    {0x28, 1, false, 1, "Safe", nullptr}, {0x29, 1, false, 1, "Smoke", nullptr}, {0x2A, 1, false, 1, "Sound", nullptr}, {0x2B, 1, false, 1, "Tampered with", nullptr}, {0x2C, 1, false, 1, "Vibration", nullptr},
    {0x2D, 1, false, 1, "Window open", nullptr}, {0x2E, 1, false, 1, "Humidity", "%"}, {0x2F, 1, false, 1, "Moisture", "%"}, {0x3A, 1, false, 1, "Button", ""}, {0x3C, 2, false, 1, "Dimmer", ""},
    {0x3D, 2, false, 1, "Count", ""}, {0x3E, 4, false, 1, "Count", ""}, {0x3F, 2, true, 0.1f, "Turned", "°"}, {0x40, 2, false, 1, "Distance", " mm"}, {0x41, 2, false, 0.1f, "Distance", " m"},
    {0x42, 3, false, 0.001f, "Duration", " s"}, {0x43, 2, false, 0.001f, "Current", " A"}, {0x44, 2, false, 0.01f, "Speed", " m/s"}, {0x45, 2, true, 0.1f, "Temperature", " °C"}, {0x46, 1, false, 0.1f, "UV", ""},
    {0x47, 2, false, 0.1f, "Volume", " l"}, {0x48, 2, false, 1, "Volume", " ml"}, {0x49, 2, false, 0.001f, "Flow", " m3/h"}, {0x4A, 2, false, 0.1f, "Voltage", " V"}, {0x4B, 3, false, 0.001f, "Gas", " m3"},
    {0x4C, 4, false, 0.001f, "Gas", " m3"}, {0x4D, 4, false, 0.001f, "Energy", " kWh"}, {0x4E, 4, false, 0.001f, "Volume", " l"}, {0x4F, 4, false, 0.001f, "Water", " l"}, {0x50, 4, false, 1, "", ""},
    {0x51, 2, false, 0.001f, "Acceleration", " m/s2"}, {0x52, 2, false, 0.001f, "Turning", "°/s"}, {0x55, 4, false, 0.001f, "Stored", " l"}, {0x56, 2, false, 1, "Conductivity", " uS/cm"}, {0x57, 1, true, 1, "Temperature", " °C"},
    {0x58, 1, true, 0.35f, "Temperature", " °C"}, {0x59, 1, true, 1, "Count", ""}, {0x5A, 2, true, 1, "Count", ""}, {0x5B, 4, true, 1, "Count", ""}, {0x5C, 4, true, 0.01f, "Power", " W"}, {0x5D, 2, true, 0.001f, "Current", " A"},
    {0x5E, 2, false, 0.01f, "Direction", "°"}, {0x5F, 2, false, 0.1f, "Rain", " mm"}, {0x60, 1, false, 1, "", ""}, {0xF0, 2, false, 1, "", ""}, {0xF1, 4, false, 1, "", ""}, {0xF2, 3, false, 1, "", ""},
};

static void tellBtHome(const uint8_t* d, size_t n, Says& to) {
  if (d[0] & 1) return to.add("Measures", "Secret: the values are encrypted");
  for (size_t at = 1; at < n;) {
    const Value* v = std::find_if(std::begin(kValues), std::end(kValues), [&](const Value& x) { return x.id == d[at]; });
    if (v == std::end(kValues) || at + 1 + v->size > n) return;  // unknown, and so is its length
    int64_t x = 0;
    for (int i = v->size - 1; i >= 0; i--) x = x << 8 | d[at + 1 + i];
    if (v->minus && x >> (v->size * 8 - 1)) x -= 1ll << v->size * 8;
    at += 1 + v->size;
    if (!v->what[0]) continue;
    const float f = v->factor;
    if (!v->unit) to.say("Measures", "%s: %s", v->what, x ? "yes" : "no");
    else to.say("Measures", "%s %.*f%s", v->what, f >= 1 ? 0 : f >= 0.1f ? 1 : f >= 0.01f ? 2 : 3, (double)x * f, v->unit);
  }
}

static float metres(int atOneMetre, float dbm) { return powf(10, (atOneMetre - dbm) / 25); }  // indoors, with things in the way
static void tellDistance(int atOneMetre, const Found& f, Says& to) {
  if (atOneMetre >= -20 || atOneMetre < -100) return;
  const float m = metres(atOneMetre, f.level);
  if (m < 1) to.add("Distance, by its own word", "Within a metre");
  else to.say("Distance, by its own word", "Roughly %d m", (int)lroundf(m));
}

static void tellData(uint16_t id, const uint8_t* d, size_t n, const Found& f, Says& to) {
  switch (id) {
    case 0xFCD2: if (n) tellBtHome(d, n, to); break;
    case 0x181A:  // thermometers with the software of atc1441 or pvvx
      if (n == 13) {
        to.say("Measures", "Temperature %.1f °C", (int16_t)be16(d + 6) / 10.0);
        to.say("Measures", "Humidity %d%%", d[8]);
        to.say("Measures", "Battery %d%%, %.2f V", d[9], be16(d + 10) / 1000.0);
      } else if (n == 15) {
        to.say("Measures", "Temperature %.1f °C", (int16_t)le16(d + 6) / 100.0);
        to.say("Measures", "Humidity %.0f%%", le16(d + 8) / 100.0);
        to.say("Measures", "Battery %d%%, %.2f V", d[12], le16(d + 10) / 1000.0);
      }
      break;
    case 0xFE95:
      if (n >= 4) {
        if (d[0] & 8) to.add("Measures", "Secret: the values are encrypted");
        to.say("Xiaomi number", "%04X", le16(d + 2));
      }
      break;
    case 0xFEAA:
      if (n >= 2 && d[0] != 0x20 && d[0] < 0x40) tellDistance((int8_t)d[1] - 41, f, to);
      if (n > 2 && d[0] == 0x10) {
        static const char* const start[] = {"http://www.", "https://www.", "http://", "https://"};
        static const char* const end[] = {".com/", ".org/", ".edu/", ".net/", ".info/", ".biz/", ".gov/", ".com", ".org", ".edu", ".net", ".info", ".biz", ".gov"};
        std::string url = d[2] < 4 ? start[d[2]] : "";
        for (size_t i = 3; i < n; i++) url += d[i] < 14 ? end[d[i]] : d[i] > 32 && d[i] < 127 ? std::string(1, (char)d[i]) : "?";
        to.add("Points to", url);
      } else if (n >= 18 && d[0] == 0) {
        to.add("Number", shown(d + 2, 10) + "\n" + shown(d + 12, 6));
      } else if (n >= 14 && d[0] == 0x20 && !d[1]) {
        if (be16(d + 2)) to.say("Measures", "Battery %.2f V", be16(d + 2) / 1000.0);
        if (be16(d + 4) != 0x8000) to.say("Measures", "Temperature %.1f °C", (int16_t)be16(d + 4) / 256.0);
        to.add("On since", span(((uint64_t)be16(d + 10) << 16 | be16(d + 12)) * 100));
      }
      break;
    case 0xFFF6:
      if (n >= 7 && !d[0]) {
        to.say("Matter", "Waits to be added, number %d", le16(d + 1) & 0xFFF);
        if (le16(d + 3)) to.say("Matter", "Maker %04X, product %04X", le16(d + 3), le16(d + 5));
      }
      break;
    case 0xFE2C:
      if (n == 3) to.say("Fast Pair", "Model %02X%02X%02X, waits to be paired", d[0], d[1], d[2]);
      break;
  }
}

static void tellMaker(uint16_t company, const uint8_t* m, size_t n, const Found& f, Says& to) {
  if (company == 0x004C && n >= 23 && m[0] == 2 && m[1] == 0x15) {
    to.add("Number", shown(m + 2, 8) + "\n" + shown(m + 10, 8));
    to.say("Place", "Group %d, beacon %d", be16(m + 18), be16(m + 20));
    tellDistance((int8_t)m[22], f, to);
  } else if (company == 0x004C && n >= 3 && m[0] == 0x12) {
    static const char* const full[] = {"Full", "Medium", "Low", "Nearly empty"};
    if (isTracker(f.kind)) to.add("Battery", full[m[2] >> 6]);
  } else if (company == 0x004C && n >= 15 && m[0] == 6) {
    to.add("HomeKit", m[2] & 1 ? "Not added to a home yet" : "Belongs to a home");
  } else if (company == 0x004C) {
    for (size_t at = 0; at + 2 <= n; at += 2 + m[at + 1])
      if (m[at] == 0x10 && at + 3 <= n) {
        const int a = m[at + 2] & 15;
        const char* s = a == 3 ? "Screen locked" : a == 7 ? "Just woke up, or idle" : a == 10 ? "Locked, sends messages to a Watch" : a == 11 ? "Somebody is using it" : a == 14 ? "In a call" : "";
        to.add("It seems", s);
      } else if (m[at] == 0x0C) to.add("It seems", "An app is open that can go on elsewhere");
  } else if (company == 0x0006 && n >= 3 && m[0] == 1) {
    if ((m[2] & 31) == 1) to.add("It seems", "Open for sharing with everyone nearby");
  } else if (company == 0x0499 && n >= 24 && m[0] == 5) {  // Ruuvi, format 5
    if (be16(m + 1) != 0x8000) to.say("Measures", "Temperature %.1f °C", (int16_t)be16(m + 1) * 0.005);
    if (be16(m + 3) != 0xFFFF) to.say("Measures", "Humidity %.0f%%", be16(m + 3) * 0.0025);
    if (be16(m + 5) != 0xFFFF) to.say("Measures", "Air pressure %.0f mbar", (be16(m + 5) + 50000) / 100.0);
    to.say("Measures", "Battery %.2f V", ((be16(m + 13) >> 5) + 1600) / 1000.0);
  }
}

static const char* about(const Found& f) {
  switch (f.kind) {
    case Spot::FindMy: return "A tag that iPhones around it report to its owner. An AirTag, or a tag of another make in Apple's network.";
    case Spot::SmartTag: return "A tag that Samsung phones around it report to its owner.";
    case Spot::GoogleTag: return "A tag that Android phones around it report to its owner.";
    case Spot::Tile: return "A tag that phones with the Tile or Life360 app report to its owner.";
    case Spot::Chipolo: return "A tag for keys and bags, found with its own app.";
    case Spot::Pebblebee: return "A tag for keys and bags.";
    case Spot::OtherTag: return "A tag that uses the format Apple and Google agreed on.";
    case Spot::Drone: return "Drones have to say who they are while they fly, under European rules.";
    case Spot::Camera: return "The radio is of a maker of cameras. That does not say that it films, or what.";
    case Spot::Glasses: return "Glasses with a camera, by Meta and Ray-Ban or by Snap.";
    case Spot::Flipper: return "A pocket tool to play with radio signals, cards and remotes.";
    case Spot::Beacon: return "It only calls out a number. Shops and museums use that to let an app know where you are.";
    default: return "";
  }
}

static bool warns(const Found& f, uint32_t now) { return isTracker(f.kind) && f.away == Away::Yes && now - f.first > 10 * 60000; }

std::vector<Fact> explain(const Found& f, uint32_t now, const std::string& network) {
  std::vector<Fact> out;
  Says to{out};
  if (warns(f, now)) out.push_back({"", "It has been around you for " + span(now - f.first) + " without its owner. Walk towards it to find it."});
  if (const char* s = about(f); *s) out.push_back({"", s});

  const char* maker = makerOf(f);
  const int number = bestNumber(f);
  if (f.name[0]) to.add("Kind", f.label[0] ? f.label : spotName(f.kind));
  else if (f.label[0] && f.kind != Spot::Wifi) to.add("Kind", spotName(f.kind));
  if (f.away != Away::Unknown) to.add("Owner", f.away == Away::Yes ? "Away for a while" : "Near, or was a moment ago");
  to.add("Maker", maker);
  if (number >= 0) to.add("Known for", kHints[kNameHint[number]].says);

  for (const Advert& a : f.seen)
    fields(a.data, a.n, [&](const Field& x) {
      if (x.type == 0xFF && x.n >= 2) tellMaker(le16(x.d), x.d + 2, x.n - 2, f, to);
      if (x.type == 0x16 && x.n >= 2) tellData(le16(x.d), x.d + 2, x.n - 2, f, to);
      if (x.type == 0x19 && x.n >= 2) to.add("Calls itself a", lookName(le16(x.d)));
      if (x.type == 0x0A && x.n) to.say("Sends with", "%d dBm", (int8_t)x.d[0]);
    });
  for (const Advert& a : f.seen) {
    const Parts p = partsOf(a.data, a.n);
    for (int i = 0; i < p.nServices + p.nWithData; i++) {
      const uint16_t id = i < p.nServices ? p.services[i] : p.withData[i - p.nServices];
      const int k = nameOf(kService, kServiceName, id);
      if (k >= 0) to.add("Services", nameAt(k));
      else to.say("Services", "Number %04X", id);
    }
    for (int i = 0; i < p.nLongs; i++) {
      int at = -1;
      for (size_t k = 0; k < std::size(kLongName); k++)
        if (!memcmp(kLong + 16 * k, p.longs[i], 16)) at = kLongName[k];
      to.add("Services", at >= 0 ? nameAt(at) : shown(p.longs[i], 8) + " ...");
    }
  }

  if (f.channel && f.kind != Spot::Station) {
    const WifiFacts& w = f.wifi;
    if (f.lock) to.add("Security", std::string(lockName(f.lock)) + (f.lock == 1 ? ", no password" : f.lock == 2 ? ", old and easy to break" : f.lock == 3 ? ", old" : f.lock == 6 ? ", each user logs in" : ""));
    if (w.wps) to.add("Security", "Has a WPS button or code");
    std::string ways = w.ways & 8 ? "Wi-Fi 6" : w.ways & 4 ? "Wi-Fi 4" : w.ways & 2 ? "Wi-Fi g, old" : w.ways & 1 ? "Wi-Fi b, very old" : "";
    if (!ways.empty()) to.add("Radio", ways + (w.wide ? ", 40 MHz wide" : ""));
    to.add("Country it says", w.country);
    to.add("Model", w.model);
    for (uint32_t m : w.makers)
      if (m) to.add("Parts and extras", makerOf(m));
  }
  if (f.channel) to.say("Channel", "%d, %d MHz", f.channel, 2407 + 5 * f.channel);
  static constexpr uint8_t none[6] = {};
  if (memcmp(f.network, none, 6)) to.add("On network", network.empty() ? spelled(f.network) : network);

  to.add("Address", spelled(f.mac));
  const bool wifi = f.channel;
  to.add("Address", f.lasting ? "Always the same" : wifi ? "Made up, not from a maker" : f.mac[0] >> 6 == 3 ? "Same until it restarts" : f.mac[0] >> 6 == 1 ? "Changes about every 15 min" : "Changes now and then");
  to.say("Signal", "Now %d, best %d dBm", (int)lroundf(f.level), f.best);
  to.say("Heard", "%u times in %s", (unsigned)f.times, span(f.last - f.first).c_str());
  to.add("Last heard", now - f.last < 3000 ? "Just now" : span(now - f.last) + " ago");
  for (const Advert& a : f.seen)
    for (size_t i = 0; i < a.n; i += 12) out.size() && !strcmp(out.back().what, "The message itself") ? void(out.back().says += "\n" + shown(a.data + i, std::min<size_t>(12, a.n - i)))
                                                                                                  : out.push_back({"The message itself", shown(a.data + i, std::min<size_t>(12, a.n - i))});
  return out;
}
