// The microphone. Its chip needs about a second after power-up before it hears anything, so it stays on while the
// screen is on. The sound of the last seconds is in memory only and goes nowhere until the user holds the left button.
#pragma once
#include <cstddef>
#include <cstdint>

namespace recorder {
void on();
void off();
bool ready();                             // it really hears something
void start(uint32_t backMs);              // read from this moment, minus backMs
size_t read(int16_t* to, size_t max);     // the next samples, 16 kHz. 0: nothing new yet
void keepGoing();                         // call it regularly
uint32_t lost();                          // samples that were overwritten before they were read, since start()
}  // namespace recorder
