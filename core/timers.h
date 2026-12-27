// The timers themselves. All times are given by the caller, in ms of a clock that never jumps.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

class Timers {
 public:
  static constexpr int kMax = 5;
  static constexpr uint32_t kLongest = 24 * 3600 - 1;  // seconds
  enum class State : uint8_t { Idle, Running, Paused, Ringing };

  struct Timer {
    bool used = false, message = false;  // message: there is a recording for it
    State state = State::Idle;
    uint32_t seconds = 0;                // as it was set
    uint32_t endAt = 0, leftMs = 0;      // endAt: while running or ringing. leftMs: while paused
    bool restored = false;               // it ran while the watch was off
  };

  // What has to survive while the chip sleeps or restarts.
  struct Save {
    static constexpr uint32_t kMagic = 0x54494D32;
    uint32_t magic;
    int64_t epochMs;  // the time of day when this was written
    struct {
      uint32_t seconds;
      int32_t leftMs;  // below zero: it is ringing, since so long
      uint8_t used, message, state, pad;
    } timer[kMax];
  };

  const Timer& at(int i) const { return list_[i]; }
  int count() const;
  int add(uint32_t seconds);  // its number, or -1 when there is no room
  void remove(int i);
  void set(int i, uint32_t seconds);
  void setMessage(int i, bool yes);
  void start(int i, uint32_t now);  // also goes on after a pause
  void pause(int i, uint32_t now);
  void reset(int i);                // back to how it was set. Also ends the ringing
  void again(int i, uint32_t seconds, uint32_t now);  // after ringing: a little longer

  bool tick(uint32_t now);          // true when one ran out
  int ringing() const;              // the one that ran out first, or -1
  bool running() const;
  uint32_t left(int i, uint32_t now) const;   // ms
  int64_t next(uint32_t now) const;           // ms until the next one runs out, or -1
  std::vector<int> order(uint32_t now) const; // running ones first, the shortest on top

  void save(Save& s, uint32_t now, int64_t epochMs) const;
  void restore(const Save& s, uint32_t now, int64_t epochMs);  // what passed in between counts
  void correct(int64_t ms);         // the time of day was wrong by this much while the watch was off
  unsigned version() const { return version_; }  // changes when there is something to keep
  void touch() { version_++; }

 private:
  std::array<Timer, kMax> list_;
  unsigned version_ = 0;
};
