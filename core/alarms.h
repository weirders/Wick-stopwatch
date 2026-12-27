// The alarm clock. All times are seconds since 1970, from a clock that is known to be right.
#pragma once
#include <array>
#include <cstdint>

class Alarms {
 public:
  static constexpr int kMax = 3;
  static constexpr int64_t kSnoozeS = 9 * 60;
  static constexpr int64_t kRingS = 5 * 60;    // nobody there: then it waits like a snooze
  static constexpr int kAlone = 2;             // so many times, and then it gives up
  static constexpr int64_t kLateS = 30 * 60;   // the watch was off: later than this it does not ring any more

  struct Alarm {
    bool used = false, on = false, message = false;
    uint8_t hour = 7, minute = 0, days = 0;    // days: bit 0 is Monday. None: once
    int64_t next = 0, again = 0;               // again: after a snooze
    int64_t since = 0;                         // it rings
    int alone = 0;
  };

  struct Save {
    static constexpr uint32_t kMagic = 0x414C4D31;
    uint32_t magic;
    struct {
      int64_t next, again;
      uint8_t hour, minute, days, used, on, message, pad[2];
    } alarm[kMax];
  };

  const Alarm& at(int i) const { return list_[i]; }
  int count() const;
  int add();                                   // its number, or -1 when there is no room
  void remove(int i);
  void set(int i, int hour, int minute, int days);  // this also switches it on
  void setOn(int i, bool on);
  void setMessage(int i, bool yes);
  void stop(int i);                            // the ringing, or the snooze
  void snooze(int i, int64_t now);
  void replan();                               // the clock was wrong

  bool tick(int64_t now, bool hold);           // true when something changed. hold: it cannot be heard now, so the ringing does not get older
  int ringing() const;                         // or -1
  int64_t next(int64_t now) const;             // seconds until one rings, or -1
  static int64_t following(int hour, int minute, int days, int64_t now);

  void save(Save& s) const;
  void restore(const Save& s);
  unsigned version() const { return version_; }

 private:
  std::array<Alarm, kMax> list_;
  unsigned version_ = 0;
};
