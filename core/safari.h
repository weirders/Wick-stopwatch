// Signal safari: each kind of device that is found becomes a small monster in a collection. The monsters themselves are in
// monsters.h, the page is in ui_safari.cpp.
#pragma once
#include <cstdint>
#include <vector>

#include "spotter.h"

int monsterOf(const Found& f, uint32_t now);  // in kMonsters. -1: not one of them

class Safari {
 public:
  static constexpr int kRoom = 64;
  struct Save {
    uint32_t version = 1;
    uint32_t trips = 0;
    uint64_t unseen = 0;            // caught, but not looked at in the collection yet
    uint32_t first[kRoom] = {};     // seconds since 1970, 1: the time was not known. 0: not caught yet
    uint16_t times[kRoom] = {};     // on how many trips
  };
  void load(const Save& s) { save_ = s; }
  const Save& save() const { return save_; }

  void start();                                   // a new trip
  void look(const Spotter& from, uint32_t now, uint32_t clock);  // clock: seconds since 1970
  std::vector<int> takeCaught();                  // new ones since the last time, the rarest first
  bool takeChanged() { return changed_ ? changed_ = false, true : false; }  // worth saving

  bool has(int monster) const { return save_.first[monster]; }
  bool fresh(int monster) const { return save_.unseen >> monster & 1; }
  void seen(int monster);
  int count() const;

 private:
  Save save_;
  uint64_t trip_ = 0;
  uint32_t looked_ = 0;
  int looks_ = 0;
  bool changed_ = false;
  std::vector<int> caught_;
};
