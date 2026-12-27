#include "stopwatch.h"

#include <algorithm>

static constexpr uint32_t kMagic = 0x57093A01;

void Stopwatch::save(Save& s, uint32_t now, int64_t epochMs) const {
  s.magic = 0;  // stays like this when the chip stops halfway
  s.epochMs = epochMs;
  s.elapsed = elapsed(now);
  s.running = running_;
  s.laps = laps_.size();
  std::copy(laps_.begin(), laps_.end(), s.lap);
  s.magic = kMagic;
}

bool Stopwatch::restore(const Save& s, uint32_t now, int64_t epochMs) {
  if (s.magic != kMagic || s.laps > kMaxLaps || s.running > 1) return false;
  laps_.assign(s.lap, s.lap + s.laps);
  if (!std::is_sorted(laps_.begin(), laps_.end()) || (s.laps && laps_.back() > s.elapsed)) {
    reset();
    return false;
  }
  before_ = s.elapsed;
  running_ = false;
  // Without a sound time of day nobody knows how long the watch was away. Then it stands still.
  const int64_t away = epochMs - s.epochMs;
  if (s.running && away >= 0 && away < 30LL * 24 * 3600 * 1000) {
    running_ = true;
    before_ += away;
    from_ = now;
  }
  return true;
}
