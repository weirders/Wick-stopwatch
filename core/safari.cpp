#include "safari.h"

#include <ctype.h>
#include <string.h>

#include <algorithm>
#include <utility>

#include "identify.h"
#include "monsters.h"

static_assert(kMonsterCount <= Safari::kRoom);

static int number(const char* id) {
  for (int i = 0; i < kMonsterCount; i++)
    if (!strcmp(kMonsters[i].id, id)) return i;
  return -1;
}

// Whole words, whatever the capitals. A star at the end: the word may go on.
static bool says(const char* text, const char* word) {
  const size_t n = strlen(word);
  const bool open = word[n - 1] == '*';
  const size_t m = n - open;
  for (const char* t = text; *t; t++) {
    if ((t != text && isalnum((uint8_t)t[-1])) || strncasecmp(t, word, m)) continue;
    if (open || !isalnum((uint8_t)t[m])) return true;
  }
  return false;
}

struct Word { const char* word; const char* id; };
// The first one that fits counts, so what says most goes first.
static const Word kWords[] = {
    {"hotspot", "hotspot"}, {"linked with windows", ""}, {"pair with windows", ""}, {"iphone*", "apple"}, {"ipad*", "apple"}, {"macbook*", "apple"}, {"imac*", "apple"}, {"find my device", "apple"},
    {"coffee", "coffee"}, {"marzocco", "coffee"}, {"nespresso", "coffee"}, {"acaia", "coffee"},
    {"robot*", "robot"}, {"mower", "robot"}, {"vacuum*", "robot"}, {"roborock*", "robot"}, {"roomba*", "robot"}, {"automower*", "robot"},
    {"meshtastic*", "mesh"}, {"meshcore*", "mesh"},
    {"xbox*", "console"}, {"playstation*", "console"}, {"nintendo*", "console"}, {"game", "console"}, {"gaming", "console"}, {"gamepad", "console"}, {"joystick", "console"}, {"console", "console"}, {"quest", "console"}, {"steamvr", "console"}, {"meta headset", "console"},
    {"lock", "lock"}, {"locks", "lock"}, {"dkey", "lock"}, {"nuki*", "lock"}, {"schlage*", "lock"}, {"yale*", "lock"},
    {"camera", "camera"}, {"cameras", "camera"}, {"doorbell*", "camera"}, {"gopro*", "camera"}, {"ring", "camera"}, {"ring-*", "camera"},
    {"printer*", "printer"}, {"epson*", "printer"}, {"laserjet*", "printer"}, {"officejet*", "printer"}, {"deskjet*", "printer"}, {"envy*", "printer"},
    {"airpods", "earbuds"}, {"earbud*", "earbuds"}, {"buds*", "earbuds"}, {"headphone*", "earbuds"}, {"headset*", "earbuds"}, {"earphone*", "earbuds"}, {"neck band", "earbuds"}, {"beats", "earbuds"}, {"jabra*", "earbuds"}, {"wh-1000*", "earbuds"}, {"wf-1000*", "earbuds"},
    {"thermometer*", "thermometer"}, {"thermobeacon", "thermometer"}, {"thermopro", "thermometer"}, {"thermo-hygrometer", "thermometer"}, {"temperature", "thermometer"}, {"humidity sensor", "thermometer"}, {"climate", "thermometer"}, {"inkbird*", "thermometer"}, {"ruuvi*", "thermometer"},
    {"sensorpush*", "thermometer"}, {"qingping*", "thermometer"}, {"govee*", "thermometer"}, {"togrill", "thermometer"}, {"probe plus", "thermometer"}, {"bluemaestro", "thermometer"}, {"moat", "thermometer"}, {"switchbot meter", "thermometer"}, {"switchbot meter plus", "thermometer"},
    {"sensor*", "sensor"}, {"detector", "sensor"}, {"alarm clock", "sensor"}, {"heart rate*", "watch"},
    {"speaker*", "speaker"}, {"tv", "speaker"}, {"television", "speaker"}, {"soundbar", "speaker"}, {"homepod*", "speaker"}, {"sonos*", "speaker"}, {"chromecast*", "speaker"}, {"airplay", "speaker"}, {"jbl*", "speaker"}, {"echo", "speaker"}, {"set-top box", "speaker"},
    {"watch", "watch"}, {"smartwatch", "watch"}, {"watches", "watch"}, {"band", "watch"}, {"fitbit*", "watch"}, {"garmin*", "watch"}, {"forerunner*", "watch"}, {"fenix*", "watch"}, {"amazfit*", "watch"},
    {"lamp*", "lamp"}, {"light*", "lamp"}, {"nightlight", "lamp"}, {"spotlight", "lamp"}, {"led", "lamp"}, {"hue", "lamp"}, {"wled*", "lamp"}, {"bulb", "lamp"}, {"avea", "lamp"}, {"casper glow", "lamp"}, {"kuler sky", "lamp"}, {"nanoleaf*", "lamp"},
    {"plug*", "plug"}, {"socket", "plug"}, {"switch", "plug"}, {"switches", "plug"}, {"relay*", "plug"}, {"outlet", "plug"}, {"shelly*", "plug"}, {"homewizard*", "plug"}, {"hwe-*", "plug"}, {"power strip", "plug"},
    {"beacon", "beacon"},
    {"small computers", "homemade"}, {"windows", "windows"}, {"surface", "windows"}, {"laptop*", "windows"}, {"desktop-*", "windows"}, {"computers", "windows"},
    {"esp", "homemade"}, {"esp32*", "homemade"}, {"esphome*", "homemade"}, {"esp_*", "homemade"}, {"tasmota*", "homemade"}, {"arduino*", "homemade"}, {"raspberry*", "homemade"}, {"home-made", "homemade"}, {"for makers", "homemade"}, {"ironos", "homemade"}, {"improv", "homemade"},
    {"apple", "apple"}, {"homekit", "sensor"},
};
static int fromWords(const char* text) {
  if (!*text) return -1;
  for (const Word& w : kWords)
    if (says(text, w.word)) return number(w.id);  // an empty id is none of them, and stops the search
  return -1;
}

int monsterOf(const Found& f, uint32_t now) {
  // An AirTag calls when its owner is a room away. Only after a while with you it is really lost.
  if (isTracker(f.kind) && f.away == Away::Yes && (int32_t)(now - f.first) > 10 * 60000) return number("lost");
  switch (f.kind) {
    case Spot::FindMy: return number("airtag");
    case Spot::SmartTag: return number("smarttag");
    case Spot::GoogleTag: return number("googletag");
    case Spot::Tile: return number("tile");
    case Spot::Chipolo: return number("chipolo");
    case Spot::Pebblebee: return number("pebblebee");
    case Spot::OtherTag: return number("othertag");
    case Spot::Drone: return number("drone");
    case Spot::Camera: return number("camera");
    case Spot::Glasses: return number("glasses");
    case Spot::Flipper: return number("flipper");
    case Spot::Beacon: return number("beacon");
    default: break;
  }
  const char* hint = knownFor(f);
  if (f.kind == Spot::Wifi) {
    if (says(f.label, "schools*")) return number("school");
    if (says(f.label, "train") || says(f.name, "trein") || says(f.name, "arriva*") || says(f.name, "qbuzz*") || says(f.name, "keolis*")) return number("train");
    if (says(f.label, "hotspot")) return number("hotspot");
    if (says(f.label, "gopro")) return number("camera");
    if (says(f.label, "printer") && !says(f.label, "direct")) return number("printer");
    if (says(f.name, "direct-*"))
      for (const char* brand : {"hp", "epson*", "canon*", "brother*", "officejet*", "laserjet*", "deskjet*", "envy*"})
        if (says(f.name, brand)) return number("printer");
    if (says(hint, "printers")) return number("printer");
    return number(f.lock == 2 ? "wep" : f.lock == 6 ? "company" : f.lock == 1 ? "opennet" : "network");
  }
  // What it says itself counts most, then its name, and only then what its maker is known for.
  int m = fromWords(f.label);
  if (m < 0 && f.seen[0].n) m = fromWords(callsItself(f));
  if (m < 0) m = fromWords(f.name);
  if (m >= 0) return m;
  // These makers make all kinds of things, or a chip inside many others.
  static const char* const vague[] = {"Weather stations, thermostats and cameras", "Google Nest: thermostats, cameras, doorbells", "Aqara sensors and hubs", "A chip in many smart home devices and home-made ones",
                                      "Smart plugs, lamps and sensors, sold under many names", "Pixel phones, Chromecast, Nest speakers and Wi-Fi", "Robot vacuum cleaners", "Vacuum cleaners and fans"};
  const bool wide = std::any_of(std::begin(vague), std::end(vague), [&](const char* v) { return !strcmp(v, hint); });
  if (!strcmp(hint, "Robot vacuum cleaners")) return number("robot");
  if (!strncmp(hint, "iPhone, iPad, Mac", 17)) return number("apple");
  if (!wide && (m = fromWords(hint)) >= 0) return m;
  if (f.kind == Spot::SmartHome) return number("sensor");
  if (f.kind == Spot::Station) return number("wifidevice");
  return f.name[0] || f.lasting || f.label[0] || *makerOf(f) ? -1 : number("phone");
}

void Safari::start() {
  trip_ = 0, looked_ = 0, looks_ = 0;
  save_.trips++;
}

void Safari::look(const Spotter& from, uint32_t now, uint32_t clock) {
  // Most devices are looked at in their first moments, and now and then again, because some tell more later.
  const bool all = looks_++ % 10 == 0;
  const uint32_t since = looked_;
  looked_ = now;
  from.each([&](const Found& f) {
    if (!all && (int32_t)(f.last - since) < 0) return;
    if (!all && f.times > 3 && (int32_t)(f.first - since) < -10000) return;
    const int m = monsterOf(f, now);
    if (m < 0 || trip_ >> m & 1) return;
    // The plain ones wait a moment: the next message may tell that it is something better.
    if (kMonsters[m].rarity == Rarity::Common && (int32_t)(now - f.first) < 3000) return;
    trip_ |= 1ull << m;
    if (save_.times[m] < 0xFFFF) save_.times[m]++;
    changed_ = true;
    if (has(m)) return;
    save_.first[m] = std::max<uint32_t>(clock, 1);
    save_.unseen |= 1ull << m;
    caught_.push_back(m);
  });
}

std::vector<int> Safari::takeCaught() {
  std::stable_sort(caught_.begin(), caught_.end(), [](int a, int b) { return kMonsters[a].rarity > kMonsters[b].rarity; });
  return std::exchange(caught_, {});
}

void Safari::seen(int m) {
  if (!fresh(m)) return;
  save_.unseen &= ~(1ull << m);
  changed_ = true;
}

int Safari::count() const {
  int n = 0;
  for (int i = 0; i < kMonsterCount; i++) n += has(i);
  return n;
}
