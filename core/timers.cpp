#include "timers.h"

#include <algorithm>

int Timers::count() const {
  return std::count_if(list_.begin(), list_.end(), [](const Timer& t) { return t.used; });
}

int Timers::add(uint32_t seconds) {
  for (int i = 0; i < kMax; i++) {
    if (list_[i].used) continue;
    list_[i] = {};
    list_[i].used = true;
    list_[i].seconds = std::min(seconds, kLongest);
    version_++;
    return i;
  }
  return -1;
}

void Timers::remove(int i) {
  list_[i] = {};
  version_++;
}

void Timers::set(int i, uint32_t seconds) {
  if (list_[i].state != State::Idle) return;
  list_[i].seconds = std::min(seconds, kLongest);
  version_++;
}

void Timers::setMessage(int i, bool yes) {
  if (!list_[i].used) return;
  list_[i].message = yes;
  version_++;
}

void Timers::start(int i, uint32_t now) {
  Timer& t = list_[i];
  if (!t.used || t.state == State::Running || t.state == State::Ringing || !t.seconds) return;
  t.endAt = now + (t.state == State::Paused ? t.leftMs : t.seconds * 1000);
  t.state = State::Running;
  t.restored = false;
  version_++;
}

void Timers::pause(int i, uint32_t now) {
  Timer& t = list_[i];
  if (t.state != State::Running) return;
  t.leftMs = std::max<uint32_t>(left(i, now), 1);
  t.state = State::Paused;
  version_++;
}

void Timers::reset(int i) {
  if (list_[i].state == State::Idle) return;
  list_[i].state = State::Idle;
  version_++;
}

void Timers::again(int i, uint32_t seconds, uint32_t now) {
  Timer& t = list_[i];
  if (!t.used) return;
  t.endAt = now + seconds * 1000;
  t.state = State::Running;
  t.restored = false;
  version_++;
}

bool Timers::tick(uint32_t now) {
  bool any = false;
  for (Timer& t : list_)
    if (t.state == State::Running && (int32_t)(now - t.endAt) >= 0) t.state = State::Ringing, any = true;
  if (any) version_++;
  return any;
}

int Timers::ringing() const {
  int first = -1;
  for (int i = 0; i < kMax; i++)
    if (list_[i].state == State::Ringing && (first < 0 || (int32_t)(list_[i].endAt - list_[first].endAt) < 0)) first = i;
  return first;
}

bool Timers::running() const {
  return std::any_of(list_.begin(), list_.end(), [](const Timer& t) { return t.state == State::Running; });
}

uint32_t Timers::left(int i, uint32_t now) const {
  const Timer& t = list_[i];
  if (t.state == State::Idle) return t.seconds * 1000;
  if (t.state == State::Paused) return t.leftMs;
  return std::max<int32_t>(t.endAt - now, 0);
}

int64_t Timers::next(uint32_t now) const {
  int64_t n = -1;
  for (int i = 0; i < kMax; i++)
    if (list_[i].state == State::Running) n = n < 0 ? left(i, now) : std::min<int64_t>(n, left(i, now));
  return ringing() >= 0 ? 0 : n;
}

std::vector<int> Timers::order(uint32_t now) const {
  std::vector<int> o;
  for (int i = 0; i < kMax; i++)
    if (list_[i].used) o.push_back(i);
  auto rank = [&](int i) { return list_[i].state == State::Idle ? 2 : list_[i].state == State::Paused ? 1 : 0; };
  std::stable_sort(o.begin(), o.end(), [&](int a, int b) {
    if (rank(a) != rank(b)) return rank(a) < rank(b);
    return !rank(a) && left(a, now) < left(b, now);  // the others keep their place
  });
  return o;
}

void Timers::save(Save& s, uint32_t now, int64_t epochMs) const {
  s = {};
  s.magic = Save::kMagic;
  s.epochMs = epochMs;
  for (int i = 0; i < kMax; i++) {
    const Timer& t = list_[i];
    const bool ends = t.state == State::Running || t.state == State::Ringing;
    s.timer[i] = {t.seconds, ends ? (int32_t)(t.endAt - now) : (int32_t)t.leftMs, t.used, t.message, (uint8_t)t.state, 0};
  }
}

void Timers::restore(const Save& s, uint32_t now, int64_t epochMs) {
  if (s.magic != Save::kMagic) return;
  const int64_t passed = std::max<int64_t>(epochMs - s.epochMs, 0);
  for (int i = 0; i < kMax; i++) {
    const auto& k = s.timer[i];
    Timer t;
    if (k.used && k.state <= (uint8_t)State::Ringing) {
      t.used = true, t.message = k.message, t.state = (State)k.state;
      t.seconds = std::min(k.seconds, kLongest);
      if (t.state == State::Paused) t.leftMs = std::max<int32_t>(k.leftMs, 1);
      if (t.state == State::Running || t.state == State::Ringing) {
        // Never further back than a day, because the clock behind this counts to 49 days only.
        t.endAt = now + (int32_t)std::max<int64_t>(k.leftMs - passed, -(int64_t)kLongest * 1000);
        t.restored = true;
      }
    }
    list_[i] = t;
  }
  version_++;
}

void Timers::correct(int64_t ms) {
  for (Timer& t : list_) {
    if (t.state != State::Running || !t.restored) continue;
    t.restored = false;
    if (ms > -(int64_t)kLongest * 1000 && ms < (int64_t)kLongest * 1000) t.endAt -= (int32_t)ms;
  }
  version_++;
}
