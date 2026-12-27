// The angle of a knife on a sharpening stone, measured with the motion sensor while the watch sticks to the blade.
//
// Gravity tells how the blade is tilted, but a stroke pushes the sensor as well and would swing a plain reading by many
// degrees. So the gyroscope follows the movement and gravity only corrects it slowly: a stroke back and forth adds up to
// nothing. The angle is the one between "down" now and "down" while the blade lay flat on the stone. That is the angle
// between the blade and the stone, whichever way the knife points, as long as the stone is level.
#pragma once
#include <cstdint>
#include <mutex>

struct Vec3 {
  float x = 0, y = 0, z = 0;
  Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
  Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
  Vec3 operator*(float f) const { return {x * f, y * f, z * f}; }
  float dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
  Vec3 cross(const Vec3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
  float length() const;
};

class Knife {  // fed by the task that reads the sensor, used by the one that draws
 public:
  static constexpr int kMin = 5, kMax = 45;
  enum State : uint8_t { Off, Zeroing, Live };

  void zero();   // the blade lies flat: wait until it is still, then call this 0 degrees
  void stop();
  State state() const;
  bool active() const { return state() != Off; }
  float angle() const;      // degrees, calmed a little for the eye
  float slope() const;      // how far from level the watch lay at zero. The stone, the blade and the sensor add up here

  // g: acceleration in g. dps: degrees per second. dt: seconds since the last call.
  void feed(const Vec3& g, const Vec3& dps, float dt);

 private:
  void restart();
  mutable std::mutex mutex_;
  State state_ = Off;
  float waited_ = 0, still_ = 0;       // seconds
  int count_ = 0;
  Vec3 sumG_, sumW_, slowG_, slowW_;
  Vec3 zero_, up_, bias_;              // up_: against gravity, as the watch sees it. bias_: what the gyroscope says at rest, rad/s
  float shown_ = 0, slope_ = 0;
};
