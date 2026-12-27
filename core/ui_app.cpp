// The page for the web app, and what the app can see and do. See app_link.h for how it is protected.
#include <time.h>

#include <algorithm>

#include <ArduinoJson.h>

#include "app_link.h"
#include "fonts_data.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static constexpr uint32_t kStateMs = 400, kSureMs = 3000;
static constexpr size_t kLines = 8, kLineChars = 700;

using Phase = AppLink::Phase;

// ---- The page --------------------------------------------------------------------------------

bool Ui::askingApp() const { return page_ == App && app && app->phase() == Phase::Asking; }

void Ui::drawApp() {
  const Phase p = app ? app->phase() : Phase::Failed;
  if (p == Phase::Asking) {
    char b[24];
    const int code = app->code();
    snprintf(b, sizeof b, "%03d %03d", code / 1000, code % 1000);
    text(app->name(), C, 88, 280, Small, theme::dim);
    text("wants to control me", C, 116, 330, Medium, theme::text);
    text(b, C, 198, 400, Digits, theme::accent);
    text("Do you see this number there too?", C, 276, 400, Small, theme::text);
    drawButtons("No", "Yes", theme::accent);
    return;
  }
  const int known = app ? app->peers() : 0;
  const bool on = p != Phase::Off && p != Phase::Failed;
  const std::string more = p == Phase::Connected  ? app->name()
                           : p == Phase::Failed   ? app->why()
                           : p == Phase::Starting ? "Bluetooth needs a moment"
                           : p == Phase::Off      ? "Your phone or laptop controls me"
                           : known                ? std::to_string(known) + (known == 1 ? " browser knows me" : " browsers know me")
                                                  : "Open the app and tap Connect";
  drawWick(C, 146, 180);
  text(p == Phase::Connected ? "Connected" : p == Phase::Failed ? "Bluetooth did not start" : p == Phase::Starting ? "Starting" : on ? "Waiting for the app" : "Web app", C, 270, 400, Medium, p == Phase::Failed ? theme::warn : theme::text);
  text(more, C, 306, 390, Small, theme::dim);
  const bool sure = trashAt_ && plat::ms() - trashAt_ < kSureMs;
  if (known) drawButtons(sure ? "Sure?" : "Forget", on ? "Turn off" : "Turn on", theme::accent);
  else drawButtons(on ? "Turn off" : "Turn on", nullptr, 0);
  drawDots();
}

void Ui::switchApp() {
  if (!app) return;
  const bool failed = app->phase() == Phase::Failed;
  screen.app = failed || !screen.app;
  if (failed) appWanted(false);
  appWanted(screen.app);
  buzz(25);
  dirty_ = true;
}

bool Ui::tapApp(int x, int y) {
  if (!app) return false;
  const int button = buttonAt(x, y);
  if (app->phase() == Phase::Asking) {
    if (button) app->answer(button > 0), buzz(25);
    return false;
  }
  if (app->peers() && button < 0) {
    const uint32_t now = plat::ms();
    if (trashAt_ && now - trashAt_ < kSureMs) app->forget(), trashAt_ = 0, buzz(40);
    else trashAt_ = std::max<uint32_t>(now, 1);
    return false;
  }
  if (!button && (app->peers() || abs(x - C) > 8 || abs(y - 370) > 42)) return false;
  switchApp();
  return true;
}

// ---- What the app sees -----------------------------------------------------------------------

static std::string cut(const std::string& s, size_t most) {
  if (s.size() <= most) return s;
  size_t n = most;
  while (n && ((uint8_t)s[n] & 0xC0) == 0x80) n--;
  return s.substr(0, n) + "…";
}

void Ui::tellApp(const char* kind, const std::string& title, const std::string& line) {
  if (!app || !app->linked()) return;
  JsonDocument d;
  d["t"] = "alert";
  d["kind"] = kind;
  d["title"] = title;
  d["text"] = cut(line, kLineChars);
  std::string s;
  serializeJson(d, s);
  app->tell(std::move(s));
}

std::string Ui::appState() {
  JsonDocument d;
  const uint32_t now = plat::ms();
  d["t"] = "state";
  d["fw"] = version;
  d["bat"] = dev_.battery;
  d["chg"] = dev_.charging;
  d["usb"] = dev_.plugged;
  d["clock"] = dev_.clockValid;
  d["lit"] = lit_;
  d["mem"] = freeMemory();
  d["page"] = std::string(1, kPageIds[page_]);
  d["row"] = row.save();
  d["busy"] = presenting_ ? "Presenting" : scanOn_ ? "Looking around" : "";
  if (ringing()) {
    const int i = rings();
    d["ring"] = i < Timers::kMax ? "Time is up" : "Alarm";
  }
  JsonObject s = d["set"].to<JsonObject>();
  s["level"] = screen.level, s["volume"] = screen.volume, s["remind"] = screen.remind;
  s["plugged"] = screen.onPlugged, s["battery"] = screen.onBattery, s["awake"] = screen.awake, s["moves"] = screen.moves;
  for (int i : timers.order(now)) {
    const auto& t = timers.at(i);
    JsonObject o = d["timers"].add<JsonObject>();
    o["i"] = i, o["s"] = t.seconds, o["st"] = (int)t.state, o["msg"] = t.message;
    // Not what is left, because then the state would be new all the time.
    if (t.state == Timers::State::Paused) o["left"] = t.leftMs;
    else if (t.state != Timers::State::Idle) o["end"] = t.endAt;
  }
  for (int i = 0; i < Alarms::kMax; i++) {
    const auto& a = alarms.at(i);
    if (!a.used) continue;
    JsonObject o = d["alarms"].add<JsonObject>();
    o["i"] = i, o["h"] = a.hour, o["m"] = a.minute, o["d"] = a.days, o["on"] = a.on, o["msg"] = a.message, o["again"] = a.again;
  }
  d["ha"] = m_.ha == HaState::Online;
  d["net"] = m_.net == NetState::Ready;
  if (m_.chat < (int)m_.chats.size()) {
    const Chat& c = m_.chats[m_.chat];
    JsonObject o = d["chat"].to<JsonObject>();
    o["agent"] = c.agent, o["title"] = c.title, o["busy"] = c.busy, o["on"] = m_.link() == LinkState::Online;
    o["at"] = m_.chat, o["of"] = m_.chats.size();
    for (size_t i = m_.lines.size() > kLines ? m_.lines.size() - kLines : 0; i < m_.lines.size(); i++) {
      JsonObject l = o["lines"].add<JsonObject>();
      l["me"] = m_.lines[i].me, l["x"] = cut(m_.lines[i].text, kLineChars);
    }
  }
  if (const Ask* a = currentAsk()) {
    JsonObject o = d["ask"].to<JsonObject>();
    o["id"] = a->id, o["title"] = a->title, o["text"] = cut(a->text, kLineChars), o["can"] = a->answer;
  }
  std::string out;
  serializeJson(d, out);
  return out;
}

// ---- What the app does -----------------------------------------------------------------------

void Ui::serveApp() {
  if (!app) return;
  app->open(page_ == App && !presenting_);
  const uint32_t now = plat::ms();
  if (askingApp() != appAsked_) {
    appAsked_ = !appAsked_;
    if (appAsked_) wake(), buzz(120);
    dirty_ = true;
  }
  if (app->phase() != appPhase_) appPhase_ = app->phase(), dirty_ |= page_ == App;
  if (app->linked() != appLinked_) {
    appLinked_ = !appLinked_;
    appSaw_.clear();
    appAt_ = 0;
    if (!appLinked_ && appTouch_) appTouch_ = false, touch(false, lx_, ly_, now);
  }
  for (std::string j; app->command(j);) appCommand(j);
  if (!appLinked_ || (appAt_ && now - appAt_ < kStateMs)) return;
  appAt_ = std::max<uint32_t>(now, 1);
  Lock l(m_.mutex);
  std::string s = appState();
  if (s == appSaw_) return;
  appSaw_ = s;
  // The app counts by its own clock, so it needs to know what this one says. That changes always, so it is not compared.
  s.insert(1, "\"now\":" + std::to_string(now) + ",");
  app->state(std::move(s));
}

void Ui::appCommand(const std::string& json) {
  JsonDocument d;
  if (deserializeJson(d, json)) return;
  const std::string c = d["c"] | "";
  const uint32_t now = plat::ms();
  if (updating()) return;
  if (c == "screen") return app->watch(d["on"] | false);
  if (c == "clock") {
    if (!dev_.clockValid) setClock(d["t"] | (int64_t)0);
    return;
  }
  // The rest is somebody who does something.
  wake();
  if (c == "wake") return;
  if (c == "touch") {
    appTouch_ = d["d"] | false;
    return touch(appTouch_, std::clamp(d["x"] | 0, 0, kScreen - 1), std::clamp(d["y"] | 0, 0, kScreen - 1), now);
  }
  if (c == "key") {
    const std::string k = d["k"] | "";
    if (presenting_) {
      const bool left = k == "left" || k == "leftHold";
      if (k == "rightHold") return stopPresenting();
      presentButton(left, true, now), presentButton(left, false, now);
    } else if (k == "left") nextItem(now);
    else if (k == "right") nextPage(now);
    else if (k == "rightHold") activate(now);
    else if (k == "map") holdBoth(kMapHoldMs), holdBoth(0);
    return;
  }
  if (c == "hush") return stopRinging(d["later"] | false);
  if (c == "say") {
    const std::string t = d["x"] | "";
    if (!t.empty() && t.size() < 4000) agents_.say(t);
    return;
  }
  if (c == "chat") return agents_.selectChat((d["step"] | 1) < 0 ? -1 : 1);
  if (c == "answer") {
    const std::string id = d["id"] | "";
    bool there = false;
    {
      Lock l(m_.mutex);
      for (auto& a : m_.asks) there |= a.id == id && a.answer;
    }
    if (there) agents_.answer(id, d["ok"] | false);
    return;
  }
  Lock l(m_.mutex);
  dirty_ = true;
  if (c == "page") {
    const std::string id = d["id"] | "";
    const size_t p = id.size() == 1 ? std::string(kPageIds).find(id[0]) : std::string::npos;
    if (p == std::string::npos || blocked() || presenting_ || m_.talk != Talk::None) return;
    alertAt_ = 0, panel_ = false;
    if (p == Map) page_ == Map ? void() : openMap(page_);
    else setPage(p);
  } else if (c == "row") {
    row.load(d["o"] | "");
    rowChanged();
  } else if (c == "timer") {
    const std::string op = d["op"] | "";
    const uint32_t s = std::clamp<int64_t>(d["s"] | (int64_t)0, 0, Timers::kLongest);
    const int i = op == "add" ? s ? timers.add(s) : -1 : d["i"] | -1;
    if (i < 0 || i >= Timers::kMax || !timers.at(i).used) return;
    if (op == "del") {
      if (timerOpen_ == i) timerFresh_ = false, closeTimer();
      timers.remove(i);
    } else if (op == "pause") timers.pause(i, now);
    else if (op == "reset") timers.reset(i);
    else timers.start(i, now);
  } else if (c == "alarm") {
    int i = d["i"] | -1;
    const int h = d["h"] | -1, m = d["m"] | -1;
    if (i < 0 && h >= 0) i = alarms.add();
    if (i < 0 || i >= Alarms::kMax || !alarms.at(i).used) return;
    if (d["del"] | false) {
      if (alarmOpen_ == i) alarmFresh_ = false, closeAlarm();
      alarms.remove(i);
      return;
    }
    if (h >= 0 && h < 24 && m >= 0 && m < 60) alarms.set(i, h, m, d["d"] | 0);
    if (!d["on"].isNull()) alarms.setOn(i, d["on"]);
  } else if (c == "set") {
    const std::string k = d["k"] | "";
    const int v = d["v"] | 0;
    if (k == "level") screen.level = std::clamp(v, kFaintest, 100);
    else if (k == "volume") voice_.volume(screen.volume = std::clamp(v, 0, 100));
    else if (k == "remind") screen.remind = std::clamp(v, 0, 60);
    else if (k == "plugged") screen.onPlugged = v;
    else if (k == "battery") screen.onBattery = v;
    else if (k == "awake") screen.awake = v;
    else if (k == "moves") screen.moves = v;
    else return;
    screenChanged();
  }
}

// Half as wide and high: every dot is the mean of four.
void Ui::showApp() {
  uint16_t* to = app ? app->frame() : nullptr;
  if (!to) return;
  const auto* from = (const uint16_t*)c_.getBuffer();
  auto swap = [](uint16_t v) { return (uint32_t)(uint16_t)(v << 8 | v >> 8); };  // the canvas has the bytes the way the screen wants them
  auto wide = [](uint32_t v) { return (v | v << 16) & 0x07E0F81F; };             // the three colours with room between them
  for (int y = 0; y < AppLink::kSide; y++) {
    const uint16_t *a = from + 2 * y * kScreen, *b = a + kScreen;
    for (int x = 0; x < AppLink::kSide; x++, a += 2, b += 2) {
      if (!(a[0] | a[1] | b[0] | b[1])) {
        *to++ = 0;
        continue;
      }
      const uint32_t sum = (wide(swap(a[0])) + wide(swap(a[1])) + wide(swap(b[0])) + wide(swap(b[1]))) >> 2 & 0x07E0F81F;
      *to++ = (uint16_t)(sum | sum >> 16);
    }
  }
  app->frameReady();
}
