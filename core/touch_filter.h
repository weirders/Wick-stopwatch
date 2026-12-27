// Turns what the touch chip reports into touches. The chip sometimes misses the finger for a moment, which would cut one
// swipe into two taps. A finger counts as gone when it stays away for kGoneMs.
#pragma once
#include <cstdint>
#include <cstdlib>

class TouchFilter {
 public:
  // Call for every look at the chip. out(down, x, y, ms) gets each change.
  template <class F>
  void feed(uint32_t ms, bool seen, int x, int y, F out) {
    if (seen) {
      // Back at a very different place: that is another finger.
      if (down_ && ms - seenAt_ > kGapMs && (abs(x - x_) > kFar || abs(y - y_) > kFar)) out(false, x_, y_, seenAt_);
      else if (down_ && x == x_ && y == y_) return void(seenAt_ = ms);
      down_ = true;
      x_ = x, y_ = y, seenAt_ = ms;
      out(true, x, y, ms);
    } else if (down_ && ms - seenAt_ >= kGoneMs) {
      down_ = false;
      out(false, x_, y_, seenAt_);
    }
  }

 private:
  static constexpr uint32_t kGoneMs = 50, kGapMs = 15;
  static constexpr int kFar = 90;
  bool down_ = false;
  int x_ = 0, y_ = 0;
  uint32_t seenAt_ = 0;
};
