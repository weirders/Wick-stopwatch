#include "alarms.h"

#include <time.h>

#include <algorithm>

int Alarms::count() const {
  return std::count_if(list_.begin(), list_.end(), [](const Alarm& a) { return a.used; });
}

int Alarms::add() {
  for (int i = 0; i < kMax; i++) {
    if (list_[i].used) continue;
    list_[i] = {};
    list_[i].used = list_[i].on = true;
    version_++;
    return i;
  }
  return -1;
}

void Alarms::remove(int i) {
  list_[i] = {};
  version_++;
}

void Alarms::set(int i, int hour, int minute, int days) {
  Alarm& a = list_[i];
  if (!a.used) return;
  a.hour = hour, a.minute = minute, a.days = days & 127;
  a.on = true;
  a.next = a.again = a.since = 0;
  version_++;
}

void Alarms::setOn(int i, bool on) {
  Alarm& a = list_[i];
  if (!a.used) return;
  a.on = on;
  a.next = a.again = a.since = 0;
  version_++;
}

void Alarms::setMessage(int i, bool yes) {
  if (!list_[i].used) return;
  list_[i].message = yes;
  version_++;
}

void Alarms::stop(int i) {
  list_[i].since = list_[i].again = 0;
  list_[i].alone = 0;
  version_++;
}

void Alarms::snooze(int i, int64_t now) {
  stop(i);
  list_[i].again = now + kSnoozeS;
}

void Alarms::replan() {
  for (Alarm& a : list_) a.next = 0;
  version_++;
}

int64_t Alarms::following(int hour, int minute, int days, int64_t now) {
  const time_t t = now;
  tm today;
  localtime_r(&t, &today);
  for (int d = 0; d < 9; d++) {
    tm l = {};
    l.tm_year = today.tm_year, l.tm_mon = today.tm_mon, l.tm_mday = today.tm_mday + d;
    l.tm_hour = hour, l.tm_min = minute;
    l.tm_isdst = -1;  // the day may have another summer time than today
    const int64_t at = mktime(&l);
    if (at > now && (!days || days & 1 << (l.tm_wday + 6) % 7)) return at;
  }
  return 0;
}

bool Alarms::tick(int64_t now, bool hold) {
  bool any = false;
  for (Alarm& a : list_) {
    if (!a.used) continue;
    if (a.on && !a.next) a.next = following(a.hour, a.minute, a.days, now), any = true;
    if (a.since) {
      if (hold) a.since = now;
      if (now - a.since < kRingS) continue;
      a.since = 0;
      if (a.alone < kAlone) a.alone++, a.again = now + kSnoozeS;
      else a.alone = 0;
      any = true;
    }
    int64_t at = 0;
    if (a.again && now >= a.again) at = a.again, a.again = 0;
    if (a.on && now >= a.next) {
      at = a.next;
      a.alone = 0, a.again = 0;
      a.on = a.days;
      a.next = a.on ? following(a.hour, a.minute, a.days, now) : 0;
    }
    if (!at) continue;
    any = true;
    if (now - at < kLateS) a.since = now;
  }
  if (any) version_++;
  return any;
}

int Alarms::ringing() const {
  for (int i = 0; i < kMax; i++)
    if (list_[i].since) return i;
  return -1;
}

int64_t Alarms::next(int64_t now) const {
  int64_t n = -1;
  for (const Alarm& a : list_)
    for (int64_t at : {a.since, a.again, a.on ? a.next : 0})
      if (a.used && at) n = n < 0 ? std::max<int64_t>(at - now, 0) : std::min(n, std::max<int64_t>(at - now, 0));
  return n;
}

void Alarms::save(Save& s) const {
  s = {};
  s.magic = Save::kMagic;
  for (int i = 0; i < kMax; i++) {
    const Alarm& a = list_[i];
    // One that rings goes on after a restart.
    s.alarm[i] = {a.next, a.since ? a.since : a.again, a.hour, a.minute, a.days, a.used, a.on, a.message, {}};
  }
}

void Alarms::restore(const Save& s) {
  if (s.magic != Save::kMagic) return;
  for (int i = 0; i < kMax; i++) {
    const auto& k = s.alarm[i];
    Alarm a;
    if (k.used && k.hour < 24 && k.minute < 60) {
      a.used = true, a.on = k.on, a.message = k.message;
      a.hour = k.hour, a.minute = k.minute, a.days = k.days & 127;
      a.next = k.next, a.again = k.again;
      const time_t t = a.next;
      tm l;
      localtime_r(&t, &l);
      if (l.tm_hour != a.hour || l.tm_min != a.minute) a.next = 0;  // another time zone was set
    }
    list_[i] = a;
  }
  version_++;
}
