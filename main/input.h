// Watches the glass and the two buttons in a task of its own, 100 times per second. Drawing a picture takes long enough to
// miss a quick tap or most of a swipe, so the drawing loop only takes what was seen in the meantime.
#pragma once
#include <cstdint>
#include <functional>

class Knife;
class Level;
class Shake;

namespace input {
struct Event {
  // Click and Hold come before the Release of the same press.
  enum Kind : uint8_t { Touch, Press, Hold, Click, Release, Red } kind;  // Red: the red button went down
  bool on;       // Touch: the finger is on the glass. Otherwise: the left button
  int16_t x, y;  // Touch only
  uint32_t ms;   // when it happened
};
// The motion sensor is only read while one of these wants it.
struct Sensors {
  Knife& knife;
  Level& level;
  Shake& shake;
};
void start(const Sensors& to);     // From now on nothing else may call M5.update()
bool next(Event& e);
void calm(bool on);                // the screen is off: look less often

// A log of the last touches, to find out on a PC why a gesture was not understood.
void secret(bool on);              // a password is typed: where the finger is stays out of the log
void note(const char* what, int a = 0, int b = 0);
void sendLog(const std::function<bool(const char* line)>& out);
}  // namespace input
