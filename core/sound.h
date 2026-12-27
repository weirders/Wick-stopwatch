// Sound for speech recognition: 16 kHz, one channel, 16 bits, in blocks so that no big piece of memory is needed.
#pragma once
#include <cstdint>
#include <deque>
#include <string>

using Sound = std::deque<std::string>;

struct SoundLevel {
  int peak = 0;      // 0..32767, without the loudest 0.2 %: a click of the button should not count
  int cut = 0;       // samples at the very limit, where the sound was cut off
  float gain = 1;    // how much louder it was made
};
// Makes quiet speech louder, up to 8 times.
SoundLevel evenOut(Sound& s);
