// How strongly a machine shakes, and how fast it goes round. The watch sticks to it with its magnet, or lies on it.
//
// The strength is the speed of the shaking in mm/s (the effective value between 10 Hz and about 650 Hz), as mechanics
// use it for machines. The sensor gives accelerations, so each frequency is turned into a speed by itself.
#pragma once
#include <array>
#include <cstdint>
#include <mutex>
#include <vector>

class Shake {  // fed by the task that reads the sensor. work() is for the one that draws
 public:
  static constexpr int kRate = 1600, kBars = 36;
  struct Reading {
    bool ready = false;
    float speed = 0;                    // mm/s
    float push = 0;                     // g, effective
    float hz = 0;                       // the strongest frequency, 0: nothing stands out
    std::array<float, kBars> bars{};    // 0 to 1, from kFrom to kTo Hz in equal steps of pitch
  };
  static constexpr float kFrom = 10, kTo = 650;

  void start();
  void stop();
  bool active() const;
  void feed(const int16_t* xyz, int n, float gPerStep, uint32_t us);  // us: a clock, when these were read
  bool work();                          // true when there is a new reading
  const Reading& reading() const { return reading_; }

 private:
  static constexpr int kSize = 1024, kHop = 512;
  mutable std::mutex mutex_;
  bool active_ = false;
  std::vector<float> ring_;             // three axes, one after the other
  uint32_t got_ = 0, done_ = 0, firstUs_ = 0, lastUs_ = 0;
  uint32_t atFirst_ = 0;                // the samples that had come by firstUs_
  // Only for work():
  std::vector<float> re_, im_, window_, power_;
  Reading reading_;
};
