// The page that looks for trackers, drones and networks nearby. A radar, a list, all that is known about one device, and
// walking towards it. It only looks while this page is open, and Wi-Fi and Tailscale are off meanwhile.
#include <math.h>

#include <algorithm>

#include "fonts_data.h"
#include "monsters.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static constexpr int kRadarY = 190, kRadarR = 128;
static constexpr int kTop = 84, kRow = 66, kBottom = kScreen - 40;
static constexpr int kChipY = 366, kChipR = 31, kChipStep = 88;
static constexpr int kDetailTop = 74, kDetailBottom = 392;
static constexpr int kFoot = 412, kFollowBackY = 428;
static constexpr int kCollectionY = 418;
static constexpr int kButtonY = 340, kButtonH = 60;  // where drawButtons() puts them
static constexpr uint32_t kFreshMs = 2000, kFollowMs = 250, kTrendMs = 3000, kLostMs = 15000, kSaveMs = 60000;
static constexpr int kEmptyBattery = 10;             // per cent
static constexpr float kWeak = -100, kStrong = -35;  // dBm: out of reach, and next to it

static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }
static uint32_t colorOf(Spot s) {
  if (s == Spot::Wifi) return theme::people[0];
  if (s == Spot::Drone || s == Spot::Camera || s == Spot::Glasses || s == Spot::Flipper) return theme::people[1];
  if (s == Spot::SmartHome) return theme::people[2];
  return isTracker(s) ? theme::warn : theme::people[4];
}
static float nearness(float dbm) { return std::clamp((dbm - kWeak) / (kStrong - kWeak), 0.0f, 1.0f); }
static std::string titleOf(const Found& f) {
  if (f.name[0]) return f.name;
  if (f.label[0]) return f.label;
  if (const char* maker = makerOf(f); *maker && !isTracker(f.kind)) return maker;
  return f.kind == Spot::Wifi ? "Hidden network" : f.kind == Spot::Bluetooth ? "Nameless" : spotName(f.kind);
}
static std::string since(uint32_t ms) {
  const unsigned min = ms / 60000;
  return min < 1 ? "" : min < 60 ? std::to_string(min) + " min" : std::to_string(min / 60) + " h " + std::to_string(min % 60) + " min";
}

// What is known about it, on one line.
std::string Ui::nearLine(const Found& f) const {
  std::string s;
  auto add = [&](const std::string& part) {
    if (!part.empty()) s += (s.empty() ? "" : ", ") + part;
  };
  if (f.kind == Spot::Wifi) {
    add(f.label);
    add(lockName(f.lock));
    if (!f.label[0]) add("channel " + std::to_string(f.channel));
    return s;
  }
  const char* maker = makerOf(f);
  if (f.name[0]) add(f.label[0] ? f.label : *maker && !isTracker(f.kind) ? maker : spotName(f.kind));
  else if (f.label[0] && !isTracker(f.kind) && titleOf(f) != maker) add(maker);
  if (f.away == Away::Yes) add("owner away");
  if (f.away == Away::No) add("owner near");
  const std::string t = since(plat::ms() - f.first);
  if (isTracker(f.kind) && !t.empty()) add("here for " + t);
  return !s.empty() ? s : isTracker(f.kind) ? "tracker" : f.lasting || f.label[0] || f.name[0] || *maker ? spotName(f.kind) : "probably a phone or watch";
}

std::vector<const Found*> Ui::nearRows() const {
  std::vector<const Found*> out;
  for (auto& f : nearAll_)
    if (groupOf(f.kind) == nearGroup_) out.push_back(&f);
  return out;
}

void Ui::refreshNear() {
  nearAll_ = spotter_.here(plat::ms());
  nearAt_ = plat::ms();
}

void Ui::startScan() {
  if (scanOn_) return;
  scanOn_ = true;
  note("scan-start");
  scanRuns(true);
  darkFrom_ = 0;
  scanFrom_ = plat::ms();
  spotter_.clear();
  safari.start();
  newOnes_.clear();
  refreshNear();
  scan_.want(true);
  near_ = Near::Radar;
  buzz(30);
  dirty_ = true;
}

// What became of it stays on the first screen, because it can end while nobody looks.
void Ui::scanEnded(ScanEnd why, uint32_t ms, int found) {
  static const char* const names[] = {"you tapped Stop", "you left the page", "battery low", "the watch restarted"};
  const uint32_t min = ms / 60000;
  scanLast_ = why == ScanEnd::Restart ? "The last one was cut off" : "Last time: " + (min ? std::to_string(min) + " min" : std::to_string(ms / 1000) + " s") + ", heard " + std::to_string(found);
  scanWhy_ = std::string("It ended: ") + names[(int)why];
  static const char* const notes[] = {"scan-stop", "scan-page", "scan-empty", "scan-cut"};
  note(notes[(int)why]);
}

void Ui::stopScan(ScanEnd why) {
  if (!scanOn_) return;
  int found = 0;
  spotter_.each([&](const Found&) { found++; });
  scanEnded(why, plat::ms() - scanFrom_, found);
  scanEndAt_ = why == ScanEnd::Battery ? 0 : std::max<uint32_t>(plat::ms(), 1);
  darkFrom_ = 0;
  scanRuns(false);
  lookForMonsters();
  if (safari.takeChanged()) safariChanged();
  scanOn_ = false;
  scan_.follow(nullptr);
  scan_.want(false);
  nearAll_.clear();
  near_ = Near::Start;
  dirty_ = true;
}

bool Ui::nearBack() {
  if (catching()) return newOnes_.clear(), dirty_ = true;
  if (near_ == Near::Start || near_ == Near::Radar) return false;
  if (near_ == Near::Follow || near_ == Near::Details) scan_.follow(nullptr);
  if (near_ == Near::Safari) closeSafari();
  near_ = near_ == Near::Log ? Near::Start : near_ == Near::Monster ? Near::Safari : near_ == Near::Safari ? (scanOn_ ? Near::Radar : Near::Start) : near_ == Near::Follow ? Near::Details : near_ == Near::Details ? Near::List : Near::Radar;
  dirty_ = true;
  return true;
}

bool Ui::lookAround() {
  const uint32_t now = plat::ms();
  if (dev_.battery >= 0 && dev_.battery <= kEmptyBattery && !dev_.plugged) {
    stopScan(ScanEnd::Battery);
    toast_ = "Battery low, stopped looking around";
    toastUntil_ = now + 5000;
    return false;
  }
  if (now - safariAt_ < kFreshMs || down_ || coastAt_) return true;
  safariAt_ = now;
  lookForMonsters();
  // Not at every one: a street full of new things would wear out the flash.
  if (now - safariSaved_ > kSaveMs && safari.takeChanged()) safariSaved_ = now, safariChanged();
  return true;
}

void Ui::watchNearby() {
  if (clearAt_ && plat::ms() - clearAt_ > 4000) clearAt_ = 0, dirty_ = true;
  if (!scanOn_ || !lookAround()) return;
  if (darkFrom_) {  // the screen is on again
    int heard = 0;
    spotter_.each([&](const Found& f) { heard += (int32_t)(f.last - darkFrom_) > 0; });
    if (darkTill_ - darkFrom_ > 5000) darkLine_ = "Heard " + std::to_string(heard) + " in the dark", darkLineAt_ = plat::ms();
    darkFrom_ = 0;
  }
  const uint32_t now = plat::ms();
  if (near_ == Near::Follow) {
    if (now - nearAt_ < kFollowMs) return;
    nearAt_ = now;
    spotter_.find(follow_.mac, follow_);
    if (now - trendAt_ >= kTrendMs) {
      const float up = follow_.level - trendFrom_;
      trend_ = up > 2.5f ? 1 : up < -2.5f ? -1 : 0;
      trendFrom_ = follow_.level, trendAt_ = now;
    }
    dirty_ = true;
  } else if (now - nearAt_ >= (near_ == Near::Details ? 1000 : kFreshMs) && !down_ && !coastAt_) {
    refreshNear();
    if (near_ == Near::Details) spotter_.find(follow_.mac, follow_);
    dirty_ = true;
  }
}

void Ui::drawNearby() {
  if (scan_.state() == ScanState::Failed) {
    drawWick(C, 130, 180);
    text("Bluetooth did not start", C, 246, 400, Medium, theme::warn);
    text(scan_.why(), C, 282, 400, Small, theme::dim);
    drawButtons("Stop", "Restart", theme::accent);
    return drawDots();
  }
  if (catching()) return drawCaught();
  switch (near_) {
    case Near::Safari: return drawSafari();
    case Near::Monster: return drawMonster();
    case Near::Log: return drawNearLog();
    case Near::Radar: return drawRadar();
    case Near::List: return drawNearList();
    case Near::Details: return drawDetails();
    case Near::Follow: return drawFollow();
    case Near::Start: break;
  }
  drawClip(c_, C, 128, 180, Clip::Safari, plat::ms());
  text("What is around me?", C, 246, 400, Medium, theme::text);
  text(scanLast_.empty() ? "I only listen. Until you leave this page" : scanLast_, C, 282, 400, Small, theme::dim);
  text(scanLast_.empty() ? "Wi-Fi and Tailscale are off" : scanWhy_, C, 308, 400, Small, theme::dim);
  drawButtons("Log", "Start", theme::accent);
  text(safariLine(), C, kCollectionY, 230, Small, theme::accent);
  drawDots();
}

void Ui::drawRadar() {
  const uint32_t now = plat::ms();
  const ScanState state = scan_.state();
  text(safariLine(), C, 38, 220, Small, theme::accent);
  c_.fillSmoothCircle(C, kRadarY, kRadarR, rgb(theme::card));
  for (int r : {kRadarR * 2 / 3, kRadarR / 3}) c_.drawCircle(C, kRadarY, r, rgb(theme::line));
  const float turn = now % 4000 / 4000.0f * 360;  // a beam that goes round
  if (state == ScanState::On) c_.fillArc(C, kRadarY, kRadarR, 0, turn, turn + 26, rgb(theme::line));
  int count[4] = {}, lone = 0;
  for (auto it = nearAll_.rbegin(); it != nearAll_.rend(); ++it) {  // the strongest on top
    const SpotGroup g = groupOf(it->kind);
    count[(int)g]++;
    lone += isTracker(it->kind) && it->away == Away::Yes;
    // How far from the middle is the signal. The direction means nothing, but each device keeps its own.
    unsigned h = 2166136261u;
    for (uint8_t b : it->mac) h = (h ^ b) * 16777619u;
    const float a = (h >> 7) % 360 * (float)M_PI / 180, r = 18 + (1 - nearness(it->level)) * (kRadarR - 26);
    const int x = C + (int)lroundf(cosf(a) * r), y = kRadarY + (int)lroundf(sinf(a) * r);
    c_.fillSmoothCircle(x, y, g == SpotGroup::Special ? 9 : 4, rgb(colorOf(it->kind)));
  }
  c_.fillSmoothCircle(C, kRadarY, 7, rgb(theme::text));
  std::string line = state == ScanState::Starting ? "One moment, Bluetooth is starting" : state == ScanState::Paused ? "Waits until the PC lets go" : "";
  if (line.empty() && !darkLine_.empty() && now - darkLineAt_ < 8000) line = darkLine_;
  if (line.empty() && lone) line = lone == 1 ? "1 tracker without its owner" : std::to_string(lone) + " trackers without their owner";
  if (line.empty() && !scan_.wifi()) line = "Bluetooth only, Wi-Fi is busy";
  if (line.empty()) line = now - scanFrom_ < 60000 ? "Stronger is closer to the middle" : "Looking for " + since(now - scanFrom_);
  text(line, C, kChipY - 44, 340, Small, lone ? theme::warn : theme::dim);
  const char* const names[] = {"Special", "Home", "Wi-Fi", "Other"};
  const uint32_t tones[] = {theme::warn, theme::people[2], theme::people[0], theme::people[4]};
  for (int i = 0; i < 4; i++) {
    const int x = C + i * kChipStep - kChipStep * 3 / 2;
    c_.fillSmoothRoundRect(x - kChipStep / 2 + 3, kChipY - kChipR, kChipStep - 6, 2 * kChipR, 24, rgb(theme::card));
    text(std::to_string(count[i]), x, kChipY - 11, kChipStep - 14, Medium, count[i] ? tones[i] : theme::faint);
    text(names[i], x, kChipY + 14, kChipStep - 12, Small, theme::dim);
  }
  text("Stop", C, kFoot + 6, 120, Small, theme::text);
  drawDots();
}

void Ui::drawNearList() {
  const auto rows = nearRows();
  if (rows.empty()) {
    drawWick(C, 180, 170);
    text(nearGroup_ == SpotGroup::Special ? "No trackers or drones" : "Nothing yet", C, 290, 400, Medium, theme::text);
    text("Still looking", C, 324, 300, Small, theme::dim);
  }
  nearScroll_ = std::clamp(nearScroll_, 0, std::max(0, (int)rows.size() * kRow + 60 - (kBottom - kTop)));
  c_.setClipRect(0, kTop, kScreen, kBottom - kTop);
  for (int i = 0; i < (int)rows.size(); i++) {
    const int y = kTop + 10 + i * kRow - nearScroll_, mid = y + kRow / 2;
    if (y > kBottom || y + kRow < kTop) continue;
    const Found& f = *rows[i];
    const uint32_t tone = colorOf(f.kind);
    for (int b = 0; b < 4; b++)  // like the bars on a phone
      c_.fillRect(C - 178 + b * 8, mid + 12 - (b + 1) * 6, 6, (b + 1) * 6, rgb(nearness(f.level) * 4 > b + 0.4f ? tone : theme::line));
    text(titleOf(f), C - 134, mid - 13, 254, Medium, theme::text, middle_left);
    text(nearLine(f), C - 134, mid + 14, 254, Small, isTracker(f.kind) && f.away == Away::Yes ? theme::warn : theme::dim, middle_left);
    text(std::to_string((int)lroundf(f.level)), C + 180, mid, 50, Small, theme::faint, middle_right);
  }
  c_.clearClipRect();
  drawBack();
  drawDots();
}

void Ui::openFollow() {
  trendFrom_ = follow_.level, trendAt_ = plat::ms(), trend_ = 0;
  near_ = Near::Follow;
  scan_.follow(&follow_);
  buzz(15);
  dirty_ = true;
}

void Ui::drawDetails() {
  const uint32_t now = plat::ms();
  Found net;
  std::string network;
  if (spotter_.find(follow_.network, net)) network = net.name;
  static constexpr int kGap = 12, kLine = 28;
  // The round glass is narrow at the top and the bottom, so everything stands in the middle.
  struct Line { std::string s; FontId f; uint32_t color; int y; };
  std::vector<Line> lines;
  // The monster of this kind of device stands above it.
  const int m = monsterOf(follow_, now), room = m < 0 ? 0 : 116;
  int y = room;
  auto put = [&](const std::string& s, int width, FontId f, uint32_t color, int height) {
    font(f, color);
    for (auto& l : wrap(s, width)) lines.push_back({l, f, color, y += height});
  };
  put(titleOf(follow_), 300, Medium, colorOf(follow_.kind), 32);
  for (auto& fact : explain(follow_, now, network)) {
    y += kGap;
    if (fact.what[0]) put(fact.what, 340, Small, theme::faint, 24);
    size_t from = 0;
    while (from <= fact.says.size()) {
      const size_t end = std::min(fact.says.find('\n', from), fact.says.size());
      put(fact.says.substr(from, end - from), 360, Small, fact.what[0] ? theme::text : theme::dim, kLine - 2);
      from = end + 1;
    }
  }
  detailScroll_ = std::clamp(detailScroll_, 0, std::max(0, y + 40 - (kDetailBottom - kDetailTop)));
  c_.setClipRect(0, kDetailTop, kScreen, kDetailBottom - kDetailTop);
  if (m >= 0 && detailScroll_ < room) drawClip(c_, C, kDetailTop + 58 - detailScroll_, 108, kMonsters[m].clip, 400);
  for (auto& l : lines)
    if (const int at = kDetailTop + l.y - detailScroll_; at > kDetailTop - 20 && at < kDetailBottom + 20) text(l.s, C, at, 390, l.f, l.color);
  c_.clearClipRect();
  drawBack();
  c_.fillSmoothRoundRect(C - 84, 398, 168, 46, 23, rgb(theme::card));
  text("Walk to it", C, 421, 150, Small, theme::accent);
}

void Ui::drawFollow() {
  const uint32_t now = plat::ms(), quiet = now - follow_.last;
  const bool lost = quiet > kLostMs;
  const float part = lost ? 0 : nearness(follow_.level);
  const uint32_t tone = lost ? theme::faint : part > 0.75f ? theme::bad : part > 0.45f ? theme::warn : theme::info;
  c_.fillArc(C, C, 222, 196, 135, 405, rgb(theme::card));
  if (part > 0.004f) c_.fillArc(C, C, 222, 196, 135, 135 + 270 * part, rgb(tone));
  c_.fillSmoothCircle(C, kFollowBackY, 27, rgb(theme::card));  // in the gap of the arc
  text(ICON_CHEVRON_LEFT, C - 1, kFollowBackY, 60, Icon, theme::text);
  drawWick(C, 122, 126);
  text(lost ? "--" : std::to_string((int)lroundf(follow_.level)), C, 226, 300, Large, tone);
  text(lost ? "Not heard for " + std::to_string(quiet / 1000) + " s" : part > 0.85f ? "Hot! It is right here" : trend_ > 0 ? "Warmer" : trend_ < 0 ? "Colder" : "Walk a few steps",
       C, 284, 340, Medium, trend_ > 0 && !lost ? theme::accent : theme::text);
  text(titleOf(follow_), C, 324, 330, Medium, theme::dim);
  text(nearLine(follow_), C, 356, 320, Small, theme::dim);
  char b[24];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", follow_.mac[0], follow_.mac[1], follow_.mac[2], follow_.mac[3], follow_.mac[4], follow_.mac[5]);
  text(b, C, 388, 250, Small, theme::faint);
}

void Ui::drawNearLog() {
  const size_t n = scan_.logged(), room = scan_.logRoom();
  drawBack();
  drawWick(C, 138, 130);
  text(std::to_string(n) + (n == 1 ? " sighting" : " sightings"), C, 226, 400, Medium, theme::text);
  text("Room for " + std::to_string(room / 1000) + ",000, then the oldest go", C, 258, 400, Small, theme::dim);
  text("USB: I restart as a USB drive", C, 290, 400, Small, theme::faint);
  text("with the log, until you press a button", C, 314, 400, Small, theme::faint);
  drawButtons(clearAt_ ? "Sure?" : "Clear", "USB", theme::accent);
}

void Ui::tapNearby(int x, int y) {
  const int button = buttonAt(x, y);
  if (scan_.state() == ScanState::Failed) {
    if (button < 0) stopScan(ScanEnd::Stop);
    if (button > 0) restart();
    return;
  }
  if (catching()) return tapCaught();
  if (near_ != Near::Start && near_ != Near::Radar && hypot(x - C, y - (near_ == Near::Follow ? kFollowBackY : 42)) < 50) return void(nearBack());
  switch (near_) {
    case Near::Safari:
    case Near::Monster: return tapSafari(x, y);
    case Near::Start:
      if (y > kCollectionY - 16) return openSafari();
      if (button > 0) startScan();
      if (button < 0) near_ = Near::Log, buzz(15);
      break;
    case Near::Log:
      if (button > 0 && scan_.logged()) scan_.usbDrive(), restart();
      if (button < 0 && scan_.logged()) {
        if (clearAt_) scan_.clearLog();
        clearAt_ = clearAt_ ? 0 : std::max<uint32_t>(plat::ms(), 1);
        buzz(20);
      }
      break;
    case Near::Radar:
      if (y < kRadarY - kRadarR) return openSafari();
      if (y > kFoot - 12 && abs(x - C) < 90) return stopScan(ScanEnd::Stop);
      if (y >= kChipY - kChipR - 10) nearGroup_ = (SpotGroup)std::clamp((x - C + 2 * kChipStep) / kChipStep, 0, 3);
      near_ = Near::List;
      nearScroll_ = 0;
      break;
    case Near::List: {
      const auto rows = nearRows();
      const int v = y - kTop - 10 + nearScroll_;
      if (y < kTop || y > kBottom || v < 0 || v / kRow >= (int)rows.size()) break;
      follow_ = *rows[v / kRow];
      near_ = Near::Details;
      detailScroll_ = 0;
      buzz(15);
      break;
    }
    case Near::Details:
      if (y > 390) openFollow();
      break;
    case Near::Follow: break;
  }
}
