// The stopwatch itself. All times are given by the caller, in ms of a clock that never jumps.
#pragma once
#include <cstdint>
#include <vector>

class Stopwatch {
 public:
  static constexpr int kMaxLaps = 99;

  // What has to survive while the chip sleeps or restarts.
  struct Save {
    uint32_t magic;
    int64_t epochMs;   // the time of day when this was written
    uint32_t elapsed;
    uint16_t running, laps;
    uint32_t lap[kMaxLaps];
  };

  bool running() const { return running_; }
  bool used() const { return running_ || before_; }
  uint32_t elapsed(uint32_t now) const { return before_ + (running_ ? now - from_ : 0); }
  const std::vector<uint32_t>& laps() const { return laps_; }  // the total time at each lap
  uint32_t lapTime(int i) const { return laps_[i] - (i ? laps_[i - 1] : 0); }

  void toggle(uint32_t at) {
    if (running_) before_ += at - from_;
    from_ = at;
    running_ = !running_;
  }
  bool lap(uint32_t at) {
    if (!running_ || laps_.size() >= kMaxLaps) return false;
    laps_.push_back(elapsed(at));
    return true;
  }
  void reset() {
    running_ = false;
    before_ = 0;
    laps_.clear();
  }

  void save(Save& s, uint32_t now, int64_t epochMs) const;
  // False when there was nothing to go on with. What passed in between counts.
  bool restore(const Save& s, uint32_t now, int64_t epochMs);
  // The time of day was wrong by this much while the watch slept.
  void correct(int64_t ms) {
    if (running_ && (int64_t)before_ + ms >= (laps_.empty() ? 0 : (int64_t)laps_.back())) before_ += ms;
  }

 private:
  bool running_ = false;
  uint32_t from_ = 0, before_ = 0;
  std::vector<uint32_t> laps_;
};
