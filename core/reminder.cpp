#include "reminder.h"

#include <string.h>

#include <algorithm>

static uint32_t nameOf(const Reminder::Item& i) {
  uint32_t h = 2166136261u;
  for (const char* p = i.title; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
  return h;
}

template <size_t N>
static void copy(char (&to)[N], const std::string& s) {
  size_t n = std::min(s.size(), N - 1);
  while (n < s.size() && n && ((uint8_t)s[n] & 0xC0) == 0x80) n--;  // not in the middle of a letter
  memcpy(to, s.data(), n);
  to[n] = 0;
}

bool Reminder::wasTold(const Item& i) const {
  return std::find(told_.begin(), told_.end(), std::pair(i.start, nameOf(i))) != told_.end();
}

std::vector<Reminder::Item> Reminder::coming(const std::vector<Appointment>* calendar, int64_t now) const {
  std::vector<Item> list;
  if (!calendar) {
    for (auto& i : kept_)
      if (i.start > now && !wasTold(i)) list.push_back(i);
    return list;
  }
  for (auto& a : *calendar) {
    if (a.allDay || a.start <= now) continue;
    Item i{a.start, {}, {}};
    copy(i.title, a.title);
    copy(i.place, a.place);
    if (!wasTold(i)) list.push_back(i);
    if (list.size() == kKeep) break;
  }
  return list;
}

std::vector<Reminder::Item> Reminder::due(const std::vector<Appointment>* calendar, int64_t now, int minutes) const {
  if (!minutes) return {};
  auto list = coming(calendar, now);
  std::erase_if(list, [&](const Item& i) { return i.start - now > minutes * 60; });
  return list;
}

int64_t Reminder::next(const std::vector<Appointment>* calendar, int64_t now, int minutes) const {
  if (!minutes) return -1;
  const auto list = coming(calendar, now);
  return list.empty() ? -1 : std::max<int64_t>(list[0].start - minutes * 60 - now, 0);
}

void Reminder::told(const Item& i) {
  if (wasTold(i)) return;
  told_.push_back({i.start, nameOf(i)});
  if (told_.size() > kTold) told_.erase(told_.begin());
}

void Reminder::save(Save& s, const std::vector<Appointment>* calendar, int64_t now) const {
  s = {};
  s.magic = Save::kMagic;
  for (auto& i : coming(calendar, now)) s.item[s.items++] = i;
  for (auto& t : told_) s.done[s.told++] = {t.first, t.second};
}

void Reminder::restore(const Save& s) {
  if (s.magic != Save::kMagic || s.items > kKeep || s.told > kTold) return;
  kept_.assign(s.item, s.item + s.items);
  for (auto& i : kept_) i.title[sizeof i.title - 1] = i.place[sizeof i.place - 1] = 0;
  told_.clear();
  for (uint32_t i = 0; i < s.told; i++) told_.push_back({s.done[i].start, s.done[i].name});
}
