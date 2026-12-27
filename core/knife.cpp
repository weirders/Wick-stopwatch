#include "knife.h"

#include <math.h>

#include <algorithm>

static constexpr float kRad = 3.14159265f / 180;
static constexpr float kSettle = 0.5f, kStill = 0.8f;       // s: the hand lets go of the button, then the blade has to lie still
static constexpr float kShakeG = 0.03f, kShakeW = 1.5f;     // g and degrees/s: more than this is not still
static constexpr float kMaxBias = 6;                        // degrees/s: more is a real turn
static constexpr float kPull = 0.5f, kLearn = 0.02f;        // how strongly gravity corrects the angle and the gyroscope
static constexpr float kStroke = 0.05f, kLeast = 0.2f;     // g: with a push like this gravity counts for half, and never less than kLeast
static constexpr float kEye = 0.12f;                        // s

float Vec3::length() const { return sqrtf(dot(*this)); }

static float between(const Vec3& a, const Vec3& b) { return atan2f(a.cross(b).length(), a.dot(b)) / kRad; }

void Knife::restart() {
  still_ = 0;
  count_ = 0;
  sumG_ = sumW_ = {};
}

void Knife::zero() {
  std::lock_guard<std::mutex> l(mutex_);
  state_ = Zeroing;
  waited_ = 0;
  restart();
}

void Knife::stop() {
  std::lock_guard<std::mutex> l(mutex_);
  state_ = Off;
}

Knife::State Knife::state() const {
  std::lock_guard<std::mutex> l(mutex_);
  return state_;
}

float Knife::angle() const {
  std::lock_guard<std::mutex> l(mutex_);
  return shown_;
}

float Knife::slope() const {
  std::lock_guard<std::mutex> l(mutex_);
  return slope_;
}

void Knife::feed(const Vec3& g, const Vec3& dps, float dt) {
  std::lock_guard<std::mutex> l(mutex_);
  if (state_ == Off || dt <= 0) return;
  dt = std::min(dt, 0.1f);
  if (state_ == Zeroing) {
    waited_ += dt;
    if (waited_ < kSettle) return;
    if (!count_) slowG_ = g, slowW_ = dps;
    const float f = std::min(1.0f, dt / 0.1f);
    slowG_ = slowG_ + (g - slowG_) * f;
    slowW_ = slowW_ + (dps - slowW_) * f;
    sumG_ = sumG_ + g;
    sumW_ = sumW_ + dps;
    count_++;
    still_ += dt;
    if ((slowG_ - sumG_ * (1.0f / count_)).length() > kShakeG || (slowW_ - sumW_ * (1.0f / count_)).length() > kShakeW ||
        slowW_.length() > kMaxBias)
      return restart();
    if (still_ < kStill) return;
    zero_ = up_ = sumG_ * (1.0f / count_);
    bias_ = sumW_ * (kRad / count_);
    slope_ = atan2f(hypotf(zero_.x, zero_.y), fabsf(zero_.z)) / kRad;
    shown_ = 0;
    state_ = Live;
    return;
  }
  // Turning the watch turns "up" the other way round in its own eyes.
  const Vec3 w = dps * kRad - bias_;
  const Vec3 half = up_ + up_.cross(w) * (dt / 2);
  up_ = up_ + half.cross(w) * dt;
  // Back and forth has to weigh the same, or the strokes would not cancel out: so only the size of the push counts.
  const Vec3 push = g - up_;
  const float trust = std::max(kLeast, 1 / (1 + push.dot(push) / (kStroke * kStroke)));
  bias_ = bias_ + up_.cross(g) * (kLearn * trust * dt);
  up_ = up_ + push * std::min(1.0f, kPull * trust * dt);
  shown_ += (between(zero_, up_) - shown_) * std::min(1.0f, dt / kEye);
}
