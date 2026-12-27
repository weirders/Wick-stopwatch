// What Wick does and when. The drawing itself is in avatar.cpp and wick_player.cpp.
#include <time.h>

#include <algorithm>

#include "platform.h"
#include "ui.h"

static bool isGarage(const Entity& e) { return e.domain() == "cover" && e.deviceClass == "garage"; }

// A button at the door has no class of its own in Home Assistant, so its name has to tell.
static bool isDoorbell(const Entity& e) {
  if (e.domain() == "event") return e.deviceClass == "doorbell";
  if (e.domain() != "binary_sensor") return false;
  std::string s = e.id + " " + e.name;
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return tolower(c); });
  return s.find("doorbell") != std::string::npos || s.find("deurbel") != std::string::npos;
}

// A moment that passes: a reaction to something that just happened. big: over the whole screen, a tap ends it.
void Ui::play(Clip c, bool big, int rounds) {
  shot_ = c;
  shotBig_ = big;
  shotAt_ = plat::ms();
  shotMs_ = clipDuration(c) * rounds;
  dirty_ = true;
}

bool Ui::playing() const { return shotMs_ && plat::ms() - shotAt_ < shotMs_; }

void Ui::greet(bool afterSleep) {
  if (afterSleep) pet.event(PetEvent::Woke);
}

bool Ui::onWick(int x, int y) const { return page_ == Home && abs(x - kScreen / 2) < 100 && y < (pet.roomOpen() ? 235 : 165); }

void Ui::livePet() {
  PetWorld w;
  w.ms = plat::ms();
  w.epoch = dev_.clockValid ? time(nullptr) : 0;
  w.hour = dev_.hour, w.minute = dev_.minute, w.weekday = dev_.weekday, w.day = dev_.day, w.month = dev_.month;
  w.battery = dev_.battery, w.charging = dev_.charging, w.plugged = dev_.plugged;
  w.screenOn = !sleepy_;
  w.online = m_.net == NetState::Ready;
  pet.tick(w);
}

Hat Ui::homeHat() const {
  if (!dev_.clockValid) return Hat::None;
  if (dev_.month == 12 && dev_.day >= 24 && dev_.day <= 26) return Hat::Christmas;
  return dev_.hour >= 23 || dev_.hour < 6 ? Hat::Night : Hat::None;
}

// What this day brings: a garage door that is open, an appointment, rain. They take turns with what he does by himself.
Clip Ui::dayClip() const {
  std::vector<Clip> all;
  const int64_t t = dev_.clockValid ? time(nullptr) : 0;
  for (auto& e : m_.controls)
    if (isGarage(e) && e.isOn()) {
      all.push_back(t && e.since && t - e.since >= kLongOpenS ? Clip::Guilty : Clip::GarageWarn);
      break;
    }
  if (t) {
    for (auto& a : m_.appointments)
      if (!a.allDay && a.start > t && a.start - t <= 3600) {
        all.push_back(a.start - t <= 600 ? Clip::Appointment : Clip::Excited);
        break;
      }
    if (const RainOutlook r = rainOutlook(m_.weather, t); r.from && r.from - t < kRainSoonS) all.push_back(Clip::Raincoat);
  }
  const size_t turn = plat::ms() / 8000 % (all.size() + 2);
  return turn < all.size() ? all[turn] : Clip::Count;
}

// The clip that fits what goes on right now.
Clip Ui::clip(bool& his) const {
  his = false;
  const Model& m = m_;
  if (wifiPage_ == WifiPage::Wait)
    return wifiWas_ == JoinState::Joining ? Clip::Connecting : wifiWas_ == JoinState::Joined ? Clip::Idle : wifiWas_ == JoinState::WrongPassword ? Clip::Wrongkey : Clip::Offline;
  if (wifiPage_ == WifiPage::Net) return Clip::Idle;
  switch (m.net) {
    case NetState::NoConfig: return Clip::Setup;
    case NetState::WifiConnecting: return Clip::Connecting;
    case NetState::WifiFailed: return Clip::Offline;
    case NetState::NeedsLogin:
    case NetState::TailscaleConnecting: return Clip::Tunnel;
    case NetState::TailscaleFailed: return Clip::Error;
    case NetState::Ready: break;
  }
  if (page_ == Agents) {
    switch (m.link()) {
      case LinkState::NotSetUp: return Clip::Setup;
      case LinkState::Denied: return Clip::Wrongkey;
      case LinkState::Offline: return m.talk == Talk::Review ? Clip::Readback : Clip::ComputerAway;
      case LinkState::Online: break;
    }
    if (m.talk == Talk::Listening) return Clip::Listening;
    if (m.talk == Talk::Reading) return Clip::Writing;
    if (m.talk == Talk::Review) return Clip::Readback;
    if (currentAsk()) return Clip::Ask;
    if (m.chats[m.chat].id.size() < 2) return Clip::Nothing;
    const Chat& chat = m.chats[m.chat];
    bool hermes = chat.agent == "Hermes";
    if (chat.busy) {
      if (!m.lines.empty() && !m.lines.back().me) return Clip::Answering;
      if (plat::ms() - busyAt_ > 20000) return Clip::Waiting;
      return hermes ? Clip::HermesThinking : Clip::ClaudeThinking;
    }
    if (m.lines.empty()) return hermes ? Clip::Hermes : Clip::Claude;
    return Clip::Idle;
  }
  if (page_ == Timer) return stopwatch.running() ? Clip::StopwatchRun : stopwatch.used() ? Clip::StopwatchPause : Clip::Idle;
  if (page_ == Remote) return pc_.state() == PcState::Failed ? Clip::Error : Clip::Searching;
  if (page_ == Nearby) return scan_.state() == ScanState::Failed ? Clip::Error : scanOn_ ? Clip::Searching : Clip::Idle;
  if (page_ == App && app) {
    const auto p = app->phase();
    return p == AppLink::Phase::Failed ? Clip::Error : p == AppLink::Phase::Waiting ? Clip::Searching : p == AppLink::Phase::Starting ? Clip::Fetching : Clip::Idle;
  }
  if (page_ == Sharpen) return knife.active() ? Clip::Waiting : Clip::Idle;
  if (m.ha == HaState::BadToken) return Clip::Wrongkey;
  if (m.ha == HaState::Connecting) return Clip::Fetching;
  // On the first page he is only sad when nothing at all can be reached.
  bool other = m.hermes == LinkState::Online || m.claude == LinkState::Online;
  if (m.ha == HaState::Offline && (page_ != Home || !other)) return Clip::Offline;
  if (page_ == Controls) return m.ha == HaState::NotSetUp ? Clip::Setup : m.listLoaded ? Clip::Nothing : Clip::Fetching;
  if (page_ == Calendar) return m.ha == HaState::NotSetUp || !m.calendars ? Clip::Setup : m.calendarLoaded ? Clip::FreeDay : Clip::Calendar;
  if (page_ == Map) return m.ha == HaState::NotSetUp ? Clip::Setup : m.trackers.empty() ? Clip::Map : Clip::Searching;
  if (currentAsk()) return Clip::Ask;
  if (dev_.battery >= 0 && dev_.battery <= 10 && !dev_.charging) return Clip::Lowbattery;
  if (const Clip c = dayClip(); c != Clip::Count) return c;
  his = true;
  return pet.clip();
}

void Ui::drawWick(int cx, int cy, int size, Hat hat) {
  uint32_t now = plat::ms();
  bool talking = page_ == Agents && m_.talk != Talk::None;
  if (playing() && !shotBig_ && !talking && !blocked()) {
    drawClip(c_, cx, cy, size, shot_, now - shotAt_, dev_.battery, hat);
    return;
  }
  bool his;
  Clip c = clip(his);
  if (his) return drawClip(c_, cx, cy, size, c, now - pet.clipAt(), 0, hat);
  if (c != clip_) clip_ = c, clipAt_ = now;
  if (c == Clip::Idle) drawAvatar(c_, cx, cy, size, Mood::Idle, now, hat);
  else drawClip(c_, cx, cy, size, c, now - clipAt_, micLevel_, hat);
}

// Looks at what changed since the last picture, and lets Wick react to it.
void Ui::react() {
  uint32_t now = plat::ms();
  if (m_.net != lastNet_) {
    lastNet_ = m_.net;
    if (m_.net == NetState::Ready) play(Clip::Connected);
  }
  // The answer in a chat that is not on the screen is complete.
  for (auto& c : m_.chats) {
    bool was = busyChats_.count(c.id);
    if (c.busy) busyChats_.insert(c.id);
    else busyChats_.erase(c.id);
    if (was && !c.busy && page_ != Agents) play(c.agent == "Hermes" ? Clip::HermesMessage : Clip::ClaudeMessage, false, 3);
  }
  if (m_.ha != HaState::Online) return;
  lookForMoves();
  bool here = page_ == Home || page_ == Controls;
  for (auto& e : m_.controls) {
    std::string& last = states_[e.id];
    if (last == e.state) continue;
    std::string before = last;
    last = e.state;
    if (isDoorbell(e) && ((e.domain() == "event" && !before.empty() && before != "unavailable" && e.available()) || (before == "off" && e.state == "on"))) ringDoor(e);
    if (before.empty() || before == "unavailable" || before == "unknown" || !e.available() || !here) continue;
    std::string d = e.domain();
    bool mine = tapped_ == e.id && now - tappedAt_ < 8000;
    if (isGarage(e)) {
      if (before == "closed") play(Clip::GarageOpen, true);
      else if (before == "open") play(Clip::GarageClose, true);
    } else if (d == "lock") {
      if (e.state == "locked") play(Clip::Lock, true);
      else if (e.state == "unlocked") play(Clip::Unlock, true);
    } else if (!isDoorbell(e) && e.isOn() && (e.deviceClass == "motion" || e.deviceClass == "occupancy")) {
      if (page_ == Home) play(Clip::Motion);
    } else if (!mine) {
      continue;
    } else if (d == "light") {
      play(e.isOn() ? Clip::LightOn : Clip::LightOff);
      pet.event(PetEvent::LightSwitched);
    } else if (d == "cover") {
      play(Clip::Blinds);
    } else if (d == "fan" && e.isOn()) {
      play(Clip::Fan, false, 2);
    } else if (d == "media_player" && e.isOn()) {
      play(Clip::Music, false, 2);
    }
  }
  for (auto& t : m_.trackers) {
    std::string& last = states_[t.id];
    if (last == t.state) continue;
    bool known = !last.empty() && last != "unavailable" && last != "unknown" && t.available();
    bool wasHome = last == "home";
    last = t.state;
    if (known && t.state == "home") pet.event(PetEvent::SomeoneHome);
    else if (known && wasHome) pet.event(PetEvent::SomeoneLeft);
    if (!known || page_ != Home) continue;
    if (t.state == "home") play(Clip::Arrived), note_ = t.name + " is home";
    else if (wasHome) play(Clip::Onway, false, 2), note_ = t.name + " left";
  }
}
