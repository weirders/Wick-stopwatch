// Says when an appointment is near, once for each. It also remembers the next few, because after full sleep there is no
// calendar until the watch is online.
#pragma once
#include <cstdint>
#include <vector>

#include "appointments.h"

class Reminder {
 public:
  static constexpr int kKeep = 6, kTold = 8;
  struct Item {
    int64_t start;
    char title[72], place[56];
  };
  struct Save {
    static constexpr uint32_t kMagic = 0x524D4431;
    uint32_t magic, items, told;
    Item item[kKeep];
    struct { int64_t start; uint32_t name; } done[kTold];
  };

  // calendar: null while it is not known. minutes: how long before, 0: never.
  std::vector<Item> due(const std::vector<Appointment>* calendar, int64_t now, int minutes) const;
  void told(const Item& i);
  int64_t next(const std::vector<Appointment>* calendar, int64_t now, int minutes) const;  // seconds until the next one, or -1
  void save(Save& s, const std::vector<Appointment>* calendar, int64_t now) const;
  void restore(const Save& s);

 private:
  std::vector<Item> coming(const std::vector<Appointment>* calendar, int64_t now) const;  // not told yet, in order of time
  bool wasTold(const Item& i) const;
  std::vector<Item> kept_;
  std::vector<std::pair<int64_t, uint32_t>> told_;
};
