#include "level.h"

#include <math.h>

#include <algorithm>

static constexpr float kDeg = 180 / 3.14159265f;
static constexpr float kEye = 0.3f;                          // s, so the bubble is calm but not slow
static constexpr float kToFlat = 0.77f, kToStand = 0.64f;    // of g towards the glass: 40 and 50 degrees
static constexpr float kSettle = 0.7f, kStill = 1.2f, kGiveUp = 12;  // s
static constexpr float kShake = 0.012f;                      // g: more than this is not still
static constexpr float kMostOff = 0.15f;                     // g: no sensor is that bad

void Level::start() {
  std::lock_guard<std::mutex> l(mutex_);
  active_ = true;
  primed_ = false;
}
void Level::stop() {
  std::lock_guard<std::mutex> l(mutex_);
  active_ = set_ = false;
  step_ = Step::None;
}
bool Level::active() const {
  std::lock_guard<std::mutex> l(mutex_);
  return active_;
}
Level::Step Level::step() const {
  std::lock_guard<std::mutex> l(mutex_);
  return step_;
}
Vec3 Level::offset() const {
  std::lock_guard<std::mutex> l(mutex_);
  return offset_;
}
void Level::setOffset(const Vec3& v) {
  std::lock_guard<std::mutex> l(mutex_);
  offset_ = v.length() < 2 * kMostOff ? v : Vec3{};
}

Level::Reading Level::measure() const {
  const Vec3 v = up_ - offset_;
  Reading r;
  r.flat = flat_;
  r.x = atan2f(v.x, fabsf(v.z)) * kDeg;
  r.y = atan2f(v.y, fabsf(v.z)) * kDeg;
  r.lean = atan2f(v.z, hypotf(v.x, v.y)) * kDeg;
  return r;
}

Level::Reading Level::reading() const {
  std::lock_guard<std::mutex> l(mutex_);
  Reading r = measure();
  r.set = set_;
  if (set_) r.x -= x0_, r.y -= y0_, r.lean -= lean0_;
  const float a = tanf(r.x / kDeg), b = tanf(r.y / kDeg);
  r.tilt = r.flat ? atanf(hypotf(a, b)) * kDeg : fabsf(r.lean);
  return r;
}

void Level::zero(bool on) {
  std::lock_guard<std::mutex> l(mutex_);
  set_ = on;
  const Reading r = measure();
  x0_ = r.x, y0_ = r.y, lean0_ = r.lean;
}

void Level::calibrate() {
  std::lock_guard<std::mutex> l(mutex_);
  step_ = Step::First;
  waited_ = moving_ = 0;
  count_ = 0;
  set_ = false;
}
void Level::turned() {
  std::lock_guard<std::mutex> l(mutex_);
  if (step_ != Step::Turn) return;
  step_ = Step::Second;
  waited_ = moving_ = 0;
  count_ = 0;
}
void Level::endCalibration() {
  std::lock_guard<std::mutex> l(mutex_);
  step_ = Step::None;
}

bool Level::still(const Vec3& up, float dt) {
  waited_ += dt;
  if (waited_ < kSettle) return false;  // the finger still leaves the glass
  if (!count_) slow_ = up, sum_ = {}, still_ = 0;
  slow_ = slow_ + (up - slow_) * std::min(1.0f, dt / 0.1f);
  sum_ = sum_ + up;
  count_++;
  still_ += dt;
  mean_ = sum_ * (1.0f / count_);
  if ((slow_ - mean_).length() > kShake) count_ = 0;
  return count_ && still_ >= kStill;
}

void Level::feed(const Vec3& up, float turn, float dt) {
  std::lock_guard<std::mutex> l(mutex_);
  if (!active_ || dt <= 0) return;
  dt = std::min(dt, 0.1f);
  if (!primed_) up_ = up, primed_ = true, flat_ = fabsf(up.z) > 0.7f;
  up_ = up_ + (up - up_) * std::min(1.0f, dt / kEye);
  const float z = fabsf(up_.z);
  const bool flat = flat_ ? z > kToStand : z > kToFlat;
  if (flat != flat_) flat_ = flat, set_ = false;  // another kind of surface

  if (step_ == Step::First || step_ == Step::Second) {
    if (step_ == Step::Second) turned_ += turn * dt;
    const bool ready = still(up, dt);
    if (!ready) {
      if (waited_ > kGiveUp || (waited_ > kSettle && fabsf(up.z) < 0.9f)) step_ = Step::Moved;
      return;
    }
    if (step_ == Step::First) {
      first_ = mean_;
      turned_ = 0;
      step_ = Step::Turn;
      return;
    }
    const float t = fmodf(fabsf(turned_), 360);
    if (t < 140 || t > 220) return void(step_ = Step::NotTurned);
    Vec3 o = (first_ + mean_) * 0.5f;
    // What is left of the slope of the table does not matter for the length: 3 degrees change it by a thousandth.
    o.z = o.z - copysignf(1, o.z);
    if (o.length() > kMostOff) return void(step_ = Step::Moved);
    offset_ = o;
    step_ = Step::Done;
  } else if (step_ == Step::Turn) {
    turned_ += turn * dt;
  }
}
