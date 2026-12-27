// A spirit level. The back of the watch lies on a shelf or a table, or against a wall or a post.
//
// "Up" is what the sensor feels at rest, in the directions of the screen: x to the right, y down, z out of the glass.
#pragma once
#include <mutex>

#include "knife.h"  // Vec3

class Level {  // fed by the task that reads the sensor, used by the one that draws
 public:
  struct Reading {
    bool flat = true;           // on its back. Otherwise it stands
    float x = 0, y = 0;         // flat: degrees that the right side and the bottom are too high
    float lean = 0;             // standing: degrees that it leans back, with the glass to the sky. Below 0: forward
    float tilt = 0;             // the whole angle, never below 0
    bool set = false;           // compared with another surface, see zero()
  };
  // The sensor itself is a bit off. Lying in the same place both ways round shows how much.
  enum class Step { None, First, Turn, Second, Done, Moved, NotTurned };

  void start();
  void stop();
  bool active() const;
  Reading reading() const;
  void zero(bool on);           // from now on compared with how it lies now, or with the real level again

  void calibrate();
  void turned();                // it lies the other way round now
  void endCalibration();
  Step step() const;
  Vec3 offset() const;
  void setOffset(const Vec3& v);
  bool calibrated() const { return offset().length() > 0; }

  // up: in g. turn: degrees per second around the axis out of the glass. dt: seconds since the last call.
  void feed(const Vec3& up, float turn, float dt);

 private:
  Reading measure() const;
  bool still(const Vec3& up, float dt);  // true once it has been still for long enough. Then mean_ is what it felt
  mutable std::mutex mutex_;
  bool active_ = false, primed_ = false, flat_ = true;
  Vec3 up_, offset_;
  bool set_ = false;
  float x0_ = 0, y0_ = 0, lean0_ = 0;
  Step step_ = Step::None;
  Vec3 first_, slow_, sum_, mean_;
  float waited_ = 0, still_ = 0, turned_ = 0, moving_ = 0;
  int count_ = 0;
};
