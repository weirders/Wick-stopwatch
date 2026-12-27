#include "spotter.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "identify.h"

const char* spotName(Spot s) {
  static const char* const names[] = {"Wi-Fi", "Bluetooth", "AirTag or Find My", "Samsung SmartTag", "Google Find Hub tag", "Tile", "Chipolo", "Pebblebee",
                                      "Tracker", "Drone", "Camera maker", "Camera glasses", "Flipper Zero", "Beacon", "Smart home", "On Wi-Fi"};
  static_assert(std::size(names) == (size_t)Spot::kCount);
  return s < Spot::kCount ? names[(int)s] : "Unknown";
}

bool isTracker(Spot s) { return s >= Spot::FindMy && s <= Spot::OtherTag; }

SpotGroup groupOf(Spot s) {
  if (s == Spot::Wifi) return SpotGroup::Wifi;
  if (s == Spot::SmartHome) return SpotGroup::Home;
  return s == Spot::Bluetooth || s == Spot::Beacon || s == Spot::Station ? SpotGroup::Other : SpotGroup::Special;
}

const char* lockName(uint8_t lock) {
  static const char* const names[] = {"", "open", "WEP", "WPA", "WPA2", "WPA3", "company"};
  return lock < std::size(names) ? names[lock] : "";
}

static void setName(Sight& s, const uint8_t* text, size_t n) {
  size_t k = 0;
  for (size_t i = 0; i < n && text[i] && k < sizeof s.name - 1; i++) s.name[k++] = text[i] < 32 || text[i] == 127 ? '?' : text[i];
  if (k < n && k == sizeof s.name - 1 && (text[k] & 0xC0) == 0x80) {  // cut in the middle of a letter
    while (k && (s.name[k - 1] & 0xC0) == 0x80) k--;
    if (k) k--;
  }
  s.name[k] = 0;
}

// The messages of Open Drone ID. The European rules (EN 4709-002) use the same ones as the American.
static bool droneMessage(const uint8_t* d, size_t n, Sight& s) {
  if (n < 3) return false;
  const int type = d[0] >> 4;
  if (type == 0xF) {  // several in one
    const size_t size = d[1], count = d[2];
    if (size != 25 || !count || count > 9 || n < 3 + size * count) return false;
    for (size_t i = 0; i < count; i++)
      if (d[3 + i * size] >> 4 != 0xF) droneMessage(d + 3 + i * size, size, s);
  } else {
    if (n < 25 || type > 5) return false;
    if (type == 0 && d[2]) setName(s, d + 2, 20);  // the serial number
  }
  s.kind = Spot::Drone;
  return true;
}

bool readDroneBeacon(const uint8_t* d, size_t n, Sight& s) { return n > 1 && droneMessage(d + 1, n - 1, s); }

bool readAdvert(const uint8_t* p, size_t n, Sight& s) {
  bool meta = false, snap = false, snapGlasses = false;
  auto tag = [&](Spot kind, Away away = Away::Unknown) { s.kind = kind, s.away = away; };
  auto service = [&](uint16_t id, const uint8_t* d, size_t size) {  // d: nullptr when it is only named
    const bool more = d && size;
    switch (id) {
      case 0xFCB2:  // the format that Apple and Google agreed on: the network, then a bit for "the owner is near"
        if (size >= 2) {
          tag(d[0] == 1 ? Spot::FindMy : d[0] == 2 ? Spot::GoogleTag : Spot::OtherTag, d[1] & 1 ? Away::No : Away::Yes);
        } else if (!isTracker(s.kind)) {
          tag(Spot::OtherTag);
        }
        break;
      case 0xFD5A:  // how long without its phone is in the lowest three bits
        tag(Spot::SmartTag, !more ? s.away : (d[0] & 7) == 2 || (d[0] & 7) == 3 ? Away::Yes : Away::No);
        break;
      case 0xFEAA:  // also used for other beacons, so the length has to fit
        if (more && (d[0] == 0x40 || d[0] == 0x41) && (size == 21 || size == 22 || size == 33 || size == 34)) tag(Spot::GoogleTag, d[0] & 1 ? Away::Yes : Away::No);
        break;
      case 0xFEED: case 0xFEEC: case 0xFD84: tag(Spot::Tile); break;
      case 0xFE33: case 0xFE65: tag(Spot::Chipolo); break;
      case 0xFA25: tag(Spot::Pebblebee); break;
      case 0xFFFA:
        if (size > 2 && d[0] == 0x0D) droneMessage(d + 2, size - 2, s);
        break;
      case 0xFD5F: case 0xFEB7: case 0xFEB8: meta = true; break;
      case 0xFE45: snapGlasses = true; break;
      case 0x3080: case 0x3081: case 0x3082: case 0x3083: tag(Spot::Flipper); break;
    }
  };
  static constexpr uint8_t base[] = {0xFB, 0x34, 0x9B, 0x5F, 0x80, 0, 0, 0x80, 0, 0x10, 0, 0};  // the short numbers, written in full
  bool luxottica = false;
  for (size_t at = 0; at < n;) {
    const size_t len = p[at++];
    if (!len) break;
    if (len > n - at) return false;
    const uint8_t type = p[at], *d = p + at + 1;
    const size_t size = len - 1;
    at += len;
    if (type == 8 || type == 9) {
      setName(s, d, size);
    } else if (type == 2 || type == 3) {
      for (size_t i = 0; i + 2 <= size; i += 2) service(d[i] | d[i + 1] << 8, nullptr, 0);
    } else if (type == 6 || type == 7) {
      for (size_t i = 0; i + 16 <= size; i += 16)
        if (!memcmp(d + i, base, 12) && !d[i + 14] && !d[i + 15]) service(d[i + 12] | d[i + 13] << 8, nullptr, 0);
    } else if (type == 0x16 && size >= 2) {
      service(d[0] | d[1] << 8, d + 2, size - 2);
    } else if (type == 0xFF && size >= 2) {
      const uint16_t company = d[0] | d[1] << 8;
      s.company = company;
      const uint8_t* m = d + 2;
      const size_t rest = size - 2;
      if (company == 0x004C && rest >= 27 && m[0] == 0x12 && m[1] == 0x19) {  // sent when the owner is not near
        const int what = m[2] >> 3 & 3;
        if (what == 2 || what == 1) tag(Spot::FindMy, Away::Yes);
        else snprintf(s.label, sizeof s.label, what == 3 ? "AirPods" : "Lost Apple device");
      } else if (company == 0x004C && rest >= 23 && m[0] == 2 && m[1] == 0x15) {
        if (s.kind == Spot::Bluetooth) s.kind = Spot::Beacon;
      } else if (company == 0x0D53) {
        luxottica = true;
      } else if (company == 0x03C2) {
        snap = true;
      } else if (company == 0x0E29) {
        tag(Spot::Flipper);
      }
    }
  }
  if (s.kind == Spot::Bluetooth) {
    if (luxottica || (snap && snapGlasses)) s.kind = Spot::Glasses;
    else if (meta) snprintf(s.label, sizeof s.label, "Meta headset or glasses");
  }
  s.advert.n = std::min(n, sizeof s.advert.data);
  memcpy(s.advert.data, p, s.advert.n);
  if (s.kind == Spot::Bluetooth || s.kind == Spot::Beacon) identifyAdvert(p, n, s);
  return true;
}

bool Found::worthLogging() const { return kind != Spot::Bluetooth || lasting || name[0]; }  // a label alone is not enough: that can be somebody's iPhone

void Spotter::heard(const Sight& s, uint32_t now) {
  if (s.rssi >= 0) return;  // 127: not measured
  std::lock_guard<std::mutex> l(mutex_);
  Found* f = nullptr;
  for (auto& x : all_)
    if (!memcmp(x.mac, s.mac, 6)) f = &x;
  if (!f) {
    if (all_.size() < kMost) {
      if (all_.empty()) all_.reserve(kMost);
      f = &all_.emplace_back();
    } else {  // what was heard longest ago goes, trackers last because the time that they stay near matters
      auto age = [&](const Found& x) { return (now - x.last) / (isTracker(x.kind) ? 8 : 1); };
      f = &*std::max_element(all_.begin(), all_.end(), [&](const Found& a, const Found& b) { return age(a) < age(b); });
      *f = Found();
    }
    (Sight&)*f = s;
    f->first = now;
    f->level = f->best = s.rssi;
    f->times = 0;
  } else {
    // Some send their name or their kind only now and then.
    const Sight was = *f;
    (Sight&)*f = s;
    if (!f->name[0]) memcpy(f->name, was.name, sizeof f->name);
    if (f->kind == Spot::Bluetooth && was.kind != Spot::Bluetooth) f->kind = was.kind;
    if (f->away == Away::Unknown) f->away = was.away;
    if (!s.label[0] || (s.kind == Spot::Bluetooth && was.kind != Spot::Bluetooth && was.label[0])) memcpy(f->label, was.label, sizeof f->label);
    if (f->company == Sight::kNoCompany) f->company = was.company;
    if (!f->wifi.model[0]) memcpy(f->wifi.model, was.wifi.model, sizeof f->wifi.model);
    f->best = std::max(f->best, s.rssi);
    // By time, so that a device that sends often does not jump and one that sends seldom still follows.
    const uint32_t dt = now - f->last;
    f->level += (s.rssi - f->level) * std::clamp(dt / 1500.0f, 0.06f, 0.7f);
    if (dt > 60000 * 10) f->first = now;  // it was away
  }
  f->last = now;
  f->times++;
  if (s.advert.n) {
    int at = -1;
    for (int i = 0; i < 3 && at < 0; i++)
      if (f->seen[i].n && sameKind(f->seen[i], s.advert)) at = i;
    if (at < 0) {  // a new kind goes to a free place, or to what was not heard for longest
      at = 0;
      for (int i = 1; i < 3; i++)
        if (f->seen[at].n && (!f->seen[i].n || now - f->seenAt[i] > now - f->seenAt[at])) at = i;
    }
    f->seen[at] = s.advert, f->seenAt[at] = now;
  }
  if (f->worthLogging() && (!f->logged || now - f->logged >= kLogMs)) {
    f->logged = std::max<uint32_t>(now, 1);
    log(*f);
  }
}

std::vector<Found> Spotter::here(uint32_t now) const {
  std::vector<Found> out;
  {
    std::lock_guard<std::mutex> l(mutex_);
    for (auto& f : all_)
      if ((int32_t)(now - f.last) < (int32_t)(f.kind == Spot::Wifi || f.channel ? kWifiHereMs : kHereMs)) out.push_back(f);
  }
  std::sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.level > b.level; });
  return out;
}

bool Spotter::find(const uint8_t mac[6], Found& out) const {
  std::lock_guard<std::mutex> l(mutex_);
  for (auto& f : all_)
    if (!memcmp(f.mac, mac, 6)) return out = f, true;
  return false;
}

void Spotter::each(const std::function<void(const Found&)>& to) const {
  std::lock_guard<std::mutex> l(mutex_);
  for (auto& f : all_) to(f);
}

void Spotter::clear() {
  std::lock_guard<std::mutex> l(mutex_);
  all_.clear();
}
