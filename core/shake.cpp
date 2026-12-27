#include "shake.h"

#include <math.h>
#include <string.h>

#include <algorithm>

static constexpr float kPi = 3.14159265f, kG = 9806.65f;  // mm/s2
static constexpr float kNew = 0.3f;     // how much one piece of a third of a second counts in the average
static constexpr float kClear = 0.25f;  // so much of the shaking has to be at one frequency to name it
static constexpr float kNoise = 0.25f;  // mm/s: below this it is the sensor itself

void Shake::start() {
  std::lock_guard<std::mutex> l(mutex_);
  if (active_) return;
  ring_.assign(3 * kSize, 0);
  re_.resize(kSize), im_.resize(kSize), window_.resize(kSize);
  power_.assign(kSize / 2, 0);
  for (int i = 0; i < kSize; i++) window_[i] = 0.5f - 0.5f * cosf(2 * kPi * i / kSize);
  got_ = done_ = atFirst_ = firstUs_ = lastUs_ = 0;
  reading_ = {};
  active_ = true;
}

void Shake::stop() {
  std::lock_guard<std::mutex> l(mutex_);
  active_ = false;
  for (auto* v : {&ring_, &re_, &im_, &window_, &power_}) std::vector<float>().swap(*v);
}

bool Shake::active() const {
  std::lock_guard<std::mutex> l(mutex_);
  return active_;
}

void Shake::feed(const int16_t* xyz, int n, float g, uint32_t us) {
  std::lock_guard<std::mutex> l(mutex_);
  if (!active_) return;
  for (int i = 0; i < n; i++, got_++)
    for (int a = 0; a < 3; a++) ring_[a * kSize + got_ % kSize] = xyz[3 * i + a] * g;
  if (!firstUs_) firstUs_ = us, atFirst_ = got_;
  lastUs_ = us;
}

static void fft(float* re, float* im, int n) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(re[i], re[j]), std::swap(im[i], im[j]);
  }
  for (int len = 2; len <= n; len <<= 1) {
    const float cs = cosf(2 * kPi / len), sn = -sinf(2 * kPi / len);
    for (int i = 0; i < n; i += len) {
      float wr = 1, wi = 0;
      for (int k = 0; k < len / 2; k++) {
        const int a = i + k, b = a + len / 2;
        const float xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
        re[b] = re[a] - xr, im[b] = im[a] - xi;
        re[a] += xr, im[a] += xi;
        const float t = wr * cs - wi * sn;
        wi = wr * sn + wi * cs, wr = t;
      }
    }
  }
}

bool Shake::work() {
  std::vector<float> now(kSize / 2, 0);
  float rate = kRate;
  bool first;
  auto load = [&](int axis, std::vector<float>& to) {
    float mean = 0;
    for (int i = 0; i < kSize; i++) mean += to[i] = ring_[axis * kSize + (got_ + i) % kSize];
    mean /= kSize;
    for (int i = 0; i < kSize; i++) to[i] = (to[i] - mean) * window_[i];
  };
  std::vector<float> last;  // the third axis
  {
    std::lock_guard<std::mutex> l(mutex_);
    if (!active_ || got_ < (uint32_t)kSize || got_ - done_ < (uint32_t)kHop) return false;
    first = !done_;
    done_ = got_;
    load(0, re_), load(1, im_);
    last.resize(kSize);
    load(2, last);
    // The clock of the sensor is not exact, and with it the frequency would be off as well.
    const uint32_t us = lastUs_ - firstUs_;
    if (us > 1000000) rate = std::clamp((got_ - atFirst_) * 1e6f / us, kRate * 0.9f, kRate * 1.1f);
  }
  auto add = [&] {  // two axes in one go come out as one sum, which is all that is needed
    fft(re_.data(), im_.data(), kSize);
    for (int k = 1; k < kSize / 2; k++) {
      const int m = kSize - k;
      now[k] += (re_[k] * re_[k] + im_[k] * im_[k] + re_[m] * re_[m] + im_[m] * im_[m]) / (kSize * (kSize * 3 / 8.0f));
    }
  };
  add();
  re_ = last;
  std::fill(im_.begin(), im_.end(), 0);
  add();

  Reading r;
  r.ready = true;
  const float step = rate / kSize;
  std::vector<float> speed(kSize / 2, 0);
  float all = 0, push = 0;
  int top = 0;
  for (int k = 1; k < kSize / 2; k++) {
    power_[k] += (now[k] - power_[k]) * (first ? 1 : kNew);
    const float f = k * step;
    if (f < kFrom || f > kTo) continue;
    const float w = 2 * kPi * f / kG;  // from g to mm/s
    speed[k] = power_[k] / (w * w);
    all += speed[k];
    push += power_[k];
    if (speed[k] > speed[top]) top = k;
  }
  r.speed = sqrtf(all);
  r.push = sqrtf(push);
  if (top > 1 && top + 1 < kSize / 2 && r.speed > kNoise && speed[top - 1] + speed[top] + speed[top + 1] > kClear * all) {
    // Between two steps: the shape of the window makes a parabola of the logarithms.
    const float a = logf(power_[top - 1] + 1e-20f), b = logf(power_[top] + 1e-20f), c = logf(power_[top + 1] + 1e-20f), d = a - 2 * b + c;
    r.hz = (top + (d < 0 ? std::clamp(0.5f * (a - c) / d, -0.5f, 0.5f) : 0)) * step;
  }
  float most = 0;
  for (int i = 0; i < kBars; i++) {
    const float lo = kFrom * powf(kTo / kFrom, i / (float)kBars), hi = kFrom * powf(kTo / kFrom, (i + 1) / (float)kBars);
    const int from = std::max(1, (int)ceilf(lo / step)), to = std::max(from, (int)ceilf(hi / step) - 1);  // a narrow bar shows the nearest one
    for (int k = from; k <= to && k < kSize / 2; k++) r.bars[i] = std::max(r.bars[i], sqrtf(speed[k]));
    most = std::max(most, r.bars[i]);
  }
  for (float& b : r.bars) b = most > 0 ? b / most * std::min(1.0f, r.speed / kNoise) : 0;
  reading_ = r;
  return true;
}
