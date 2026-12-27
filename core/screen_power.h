// When the screen is lit and when the watch sleeps fully. The red button puts it to sleep and wakes it. While the screen is
// dark nothing else does, except a message.
#pragma once
#include <algorithm>
#include <cstdint>

class ScreenPower {
 public:
  static constexpr uint32_t kDimAfterMs = 15000, kOffAfterMs = 30000, kSleepAfterMs = 5 * 60 * 1000;
  // A screen that stays on is dimmed after two minutes and moves a little every minute. Otherwise the same dots of the
  // AMOLED would light all day and wear out.
  static constexpr uint32_t kCalmAfterMs = 120000;
  static constexpr uint32_t kTimingMs = 30 * 60 * 1000;  // so long the screen stays on for a running stopwatch or a knife
  static constexpr int kMinLevel = 5, kMaxLevel = 100;   // per cent
  static constexpr int kFull = 255, kDim = 27, kCalm = 47, kFaintest = 8;  // kDim and kCalm: per cent of the chosen level

  struct Now {
    uint32_t ms;
    int level;                       // the slider in the settings
    bool plugged, onPlugged, onBattery;
    bool timing, sharpening, presenting;
    bool scanning = false;           // goes on when the screen goes off, so the watch may not sleep
    bool awake = false;              // the switch in the settings: dark, but never fully asleep
  };

  void begin(uint32_t ms) { usedAt_ = ms; }
  void used(uint32_t ms) { usedAt_ = ms, resting_ = false; }  // touch or a side button, while the screen is lit
  void busy(uint32_t ms) { if (!dark()) usedAt_ = ms; }       // something goes on that needs the screen
  void message(uint32_t ms) { usedAt_ = ms, off_ = false; }   // lights a resting watch for a while
  void cable(uint32_t ms) { if (!resting_) message(ms); }
  void button(uint32_t ms) {
    const bool wake = dark();
    resting_ = off_ = !wake;
    usedAt_ = ms;
  }

  bool dark() const { return !lit_ || off_; }
  uint32_t idle(uint32_t ms) const { return (int32_t)(ms - usedAt_) > 0 ? ms - usedAt_ : 0; }
  bool stays(const Now& n) const {
    if (n.presenting) return true;  // never dark and never asleep in the middle of a talk
    if (resting_) return false;
    return (n.plugged ? n.onPlugged : n.onBattery) || ((n.timing || n.sharpening) && idle(n.ms) < kTimingMs);
  }
  bool dimmed(const Now& n) const { return idle(n.ms) > kDimAfterMs && (n.presenting || !stays(n)); }

  // For the screen: 0 is off.
  int brightness(const Now& n) {
    const uint32_t i = idle(n.ms);
    const int full = std::clamp(n.level, kMinLevel, kMaxLevel) * kFull / 100;
    int b = full;
    if (off_ || (!stays(n) && i > kOffAfterMs)) b = 0;
    else if (dimmed(n)) b = std::max(full * kDim / 100, kFaintest);
    else if (stays(n) && i > kCalmAfterMs && !n.sharpening) b = std::max(full * kCalm / 100, kFaintest);
    lit_ = b > 0;
    return b;
  }
  bool sleeps(const Now& n) const { return idle(n.ms) > kSleepAfterMs && !stays(n) && !n.plugged && !n.scanning && !n.awake; }

 private:
  uint32_t usedAt_ = 0;
  bool resting_ = false, off_ = false, lit_ = true;  // resting: the red button was the last thing pressed
};
