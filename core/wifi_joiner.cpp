#include "wifi_joiner.h"

#include <string.h>

#include <algorithm>

static constexpr uint32_t kJoinMs = 20000;       // with getting an address
static constexpr uint32_t kScanMs = 8000;        // longer than any scan takes
static constexpr uint32_t kLeaveMs = 1000;
static constexpr uint32_t kSkipMs = 60000;       // a network that failed waits this long when there is another one
static constexpr uint32_t kWatchMs = 6000;       // between two scans for the page
static constexpr int kHomeFrom = -78;            // dBm: from here on the one from settings.toml goes before a stronger one

static bool isPassword(int reason) {  // from wifi_err_reason_t: what a wrong password looks like
  return reason == 2 || reason == 14 || reason == 15 || reason == 202 || reason == 204;
}
static bool isMissing(int reason) { return reason == 201 || (reason >= 210 && reason <= 212); }

void WifiJoiner::begin(const std::string& home, const std::string& password, const Save* s) {
  std::lock_guard l(mutex_);
  known_.assign(1, {home, password});
  int last = 0;
  if (s && s->version == Save::kVersion && s->count <= kMost)
    for (int i = 0; i < s->count; i++) {
      Known k{std::string(s->nets[i].name, strnlen(s->nets[i].name, 32)), std::string(s->nets[i].password, strnlen(s->nets[i].password, 64))};
      if (k.name.empty() || k.name == home) continue;
      known_.push_back(k);
      if (s->last == i + 1) last = known_.size() - 1;
    }
  now_ = known_[last];
  stored_ = all();
  fresh_ = true;  // the one from last time first, without looking around
}

std::string WifiJoiner::all() const {
  std::string s = now_.name;
  for (auto& k : known_) s += "\n" + k.name + "\n" + k.password;
  return s;
}

bool WifiJoiner::look(uint32_t now) {
  if (!radio_.scan()) return false;
  scanning_ = true, scanFrom_ = now;
  return true;
}

bool WifiJoiner::takeSave(Save& s) {
  std::lock_guard l(mutex_);
  if (!save_) return false;
  save_ = false;
  if (const std::string is = all(); is == stored_) return false;
  else stored_ = is;
  s = Save();
  for (size_t i = 1; i < known_.size() && s.count < kMost; i++) {
    auto& to = s.nets[s.count++];
    known_[i].name.copy(to.name, 32);
    known_[i].password.copy(to.password, 64);
    if (known_[i].name == now_.name) s.last = s.count;
  }
  return true;
}

WifiJoiner::Known* WifiJoiner::find(const std::string& name) {
  for (auto& k : known_)
    if (k.name == name) return &k;
  return nullptr;
}

const WifiJoiner::Known* WifiJoiner::best(uint32_t now) const {
  const Known* best = nullptr;
  int points = 0;
  for (auto& s : seen_)
    for (auto& k : known_) {
      if (k.name != s.name || s.lock == WifiNet::Company) continue;
      int p = s.rssi;
      if (&k == &known_[0] && s.rssi >= kHomeFrom) p += 200;
      if (k.failedAt && now - k.failedAt < kSkipMs) p -= 1000;
      if (!best || p > points) best = &k, points = p;
    }
  return best;
}

void WifiJoiner::start(const Known& k, uint32_t now, bool asked) {
  if (&k != &now_) now_ = k;
  isAsked_ = asked;
  if (asked) shown_ = JoinState::Joining;
  eventOn_ = eventOff_ = false;
  doing_ = Doing::Joining;
  since_ = now;
  if (!radio_.connect(now_.name, now_.password)) failed(-1, now);
}

void WifiJoiner::failed(int reason, uint32_t now) {
  // A handshake can fail once with the right password too.
  if (reason != 0 && reason != -1 && !isMissing(reason) && ++tries_ < 2) {
    nextAt_ = now + 300, fresh_ = true;
    doing_ = Doing::Nothing;
    reason_ = reason;
    return;
  }
  tries_ = 0;
  reason_ = reason;
  doing_ = Doing::Nothing;
  rounds_++;
  if (Known* k = find(now_.name)) k->failedAt = std::max<uint32_t>(now, 1);
  if (isAsked_) shown_ = isPassword(reason) ? JoinState::WrongPassword : isMissing(reason) ? JoinState::NotFound : JoinState::Failed;
  isAsked_ = false;
  fresh_ = false;
  nextAt_ = now + (rounds_ < 6 || watch_ ? 1000 : 12000);  // looking around costs battery
}

void WifiJoiner::step(uint32_t now) {
  std::lock_guard l(mutex_);
  stepAt_ = now;
  if (paused_) return;
  if (eventScan_) {
    eventScan_ = false;
    if (doing_ == Doing::Scanning) doing_ = Doing::Nothing, nextAt_ = now;
    scanAt_ = now;
  }
  switch (doing_) {
    case Doing::On:
      if (eventOff_) {
        eventOff_ = false;
        reason_ = eventReason_;
        doing_ = Doing::Nothing;
        fresh_ = true, tries_ = 0, nextAt_ = now;  // the same one again first
        if (shown_ == JoinState::Joined) shown_ = JoinState::Off;
        break;
      }
      if (wants_ && asked_.name == now_.name && asked_.password == now_.password) {
        wants_ = false, shown_ = JoinState::Joined;
      } else if (wants_) {
        radio_.drop();
        doing_ = Doing::Leaving, since_ = now, eventOff_ = false;
      } else if (watch_ && (!scanAt_ || now - scanAt_ >= kWatchMs)) {
        scanAt_ = now;
        look(now);
      }
      return;
    case Doing::Leaving:
      if (!eventOff_ && now - since_ < kLeaveMs) return;
      doing_ = Doing::Nothing, nextAt_ = now;
      break;
    case Doing::Scanning:
      if (now - since_ < kScanMs) return;
      doing_ = Doing::Nothing, nextAt_ = now;
      break;
    case Doing::Joining:
      if (eventOn_) {
        eventOn_ = false;
        doing_ = Doing::On;
        tries_ = rounds_ = reason_ = 0;
        Known* k = find(now_.name);
        if (!k) {
          if (known_.size() > kMost) known_.erase(known_.begin() + 1);
          known_.push_back(now_);
        } else if (k != &known_[0]) {
          k->password = now_.password;
          std::rotate(k, k + 1, &known_.back() + 1);  // what was used last goes last
        }
        if (Known* same = find(now_.name)) same->failedAt = 0;
        save_ = true;
        if (isAsked_) shown_ = JoinState::Joined;
        isAsked_ = false;
        scanAt_ = now;
      } else if (wants_ && !isAsked_) {
        radio_.drop();
        doing_ = Doing::Leaving, since_ = now, eventOff_ = false;
      } else if (eventOff_) {
        eventOff_ = false;
        failed(eventReason_, now);
      } else if (now - since_ > kJoinMs) {
        radio_.drop();
        failed(0, now);
      }
      return;
    case Doing::Nothing: break;
  }

  if (scanning_ && now - scanFrom_ < 4000) return;  // no radio joins while it looks around
  if (wants_) {
    wants_ = false, tries_ = 0;
    const Known k = asked_;
    return start(k, now, true);
  }
  if ((int32_t)(now - nextAt_) < 0) return;
  if (fresh_) {
    fresh_ = false;
    return start(now_, now, isAsked_);
  }
  if (now - scanAt_ > 3000 || !scanAt_) {
    eventScan_ = false;
    doing_ = Doing::Scanning, since_ = now;
    if (!look(now)) doing_ = Doing::Nothing, nextAt_ = now + 1000;
    return;
  }
  if (const Known* k = best(now)) return start(*k, now, false);
  // Nothing known. The one from settings.toml may hide its name, so that one is worth a try.
  start(known_[0], now, false);
}

void WifiJoiner::pause(bool on) {
  std::lock_guard l(mutex_);
  if (paused_ == on) return;
  paused_ = on;
  doing_ = Doing::Nothing;
  eventOn_ = eventOff_ = eventScan_ = wants_ = isAsked_ = scanning_ = false;
  tries_ = rounds_ = 0;
  fresh_ = true, nextAt_ = 0;
  shown_ = JoinState::Off;
}

bool WifiJoiner::lost() {
  std::lock_guard l(mutex_);
  return doing_ != Doing::On && rounds_ > 1;
}

void WifiJoiner::scanned(std::vector<WifiNet> seen) {
  std::vector<WifiNet> one;  // a network with more than one box is in the list once, with the strongest
  std::sort(seen.begin(), seen.end(), [](const WifiNet& a, const WifiNet& b) { return a.rssi > b.rssi; });
  for (auto& s : seen)
    if (!s.name.empty() && std::none_of(one.begin(), one.end(), [&](const WifiNet& o) { return o.name == s.name; })) one.push_back(s);
  std::lock_guard l(mutex_);
  if (paused_) return;
  scanning_ = false;
  seen_ = std::move(one);
  eventScan_ = true;
}
void WifiJoiner::connected() {
  std::lock_guard l(mutex_);
  eventOn_ = true;
}
void WifiJoiner::disconnected(int reason) {
  std::lock_guard l(mutex_);
  eventOff_ = true, eventReason_ = reason;
}

void WifiJoiner::watch(bool on) {
  std::lock_guard l(mutex_);
  if (on && !watch_) scanAt_ = 0, nextAt_ = 0;
  watch_ = on;
  if (!on) shown_ = JoinState::Off;
}

std::vector<WifiNet> WifiJoiner::nets() {
  std::lock_guard l(mutex_);
  std::vector<WifiNet> out = seen_;
  for (auto& k : known_)
    if (std::none_of(out.begin(), out.end(), [&](const WifiNet& s) { return s.name == k.name; })) out.push_back({k.name});
  for (auto& n : out) {
    n.known = find(n.name);
    n.home = n.name == known_[0].name;
    n.joined = doing_ == Doing::On && n.name == now_.name;
  }
  auto rank = [](const WifiNet& n) { return n.joined ? 0 : n.rssi == -127 ? 3 : n.known ? 1 : 2; };
  std::stable_sort(out.begin(), out.end(), [&](const WifiNet& a, const WifiNet& b) { return rank(a) != rank(b) ? rank(a) < rank(b) : a.rssi > b.rssi; });
  return out;
}

void WifiJoiner::join(const std::string& name, const std::string& password) {
  std::lock_guard l(mutex_);
  if (paused_) return;
  const Known* k = find(name);
  asked_ = {name, password.empty() && k ? k->password : password};
  wants_ = true;
  shown_ = JoinState::Joining;
}

void WifiJoiner::forget(const std::string& name) {
  std::lock_guard l(mutex_);
  Known* k = find(name);
  if (!k || k == &known_[0]) return;  // that one is in the settings
  known_.erase(known_.begin() + (k - known_.data()));
  save_ = true;
  if (now_.name != name) return;
  if (doing_ == Doing::On || doing_ == Doing::Joining) {
    radio_.drop();
    doing_ = Doing::Leaving, since_ = stepAt_, eventOff_ = false;
  }
  now_ = known_[0];
  fresh_ = false;
}

JoinState WifiJoiner::state() {
  std::lock_guard l(mutex_);
  return shown_;
}

std::string WifiJoiner::current() {
  std::lock_guard l(mutex_);
  return doing_ == Doing::On ? now_.name : "";
}
