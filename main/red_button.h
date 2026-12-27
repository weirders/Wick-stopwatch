// The red button and the green light next to the glass. Both belong to the power chip (M5PM1), not to the ESP32.
#pragma once

namespace red {
void begin();      // from now on a click no longer restarts the watch
bool pressed();    // true once for each press. Call it often, from one task
bool answers();    // false: the power chip does not talk, so the button cannot be read
bool armToWake();  // before full sleep: a click restarts the watch again, which is how it wakes. False: that did not work
void light(bool on);
}  // namespace red
