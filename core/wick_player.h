// Plays Wick's vector animations into a 16-bit canvas buffer. No libraries, no allocation, single-precision floats only.
#pragma once
#include <cstdint>

#include "wick_anim.h"

enum class WickHat : uint8_t { None = 1, Hermes = 2, Night = 3, Christmas = 4 };

struct WickTarget {
  uint16_t* pixels;  // RGB565
  int width, height;
  bool swapped;      // true for M5Canvas, which keeps the two bytes of a pixel swapped
};

struct WickInfo {
  uint32_t ms;  // length of one round
  bool loop;    // false: plays once and keeps its last picture
};
WickInfo wickInfo(Clip clip);

// Draws one moment of a clip, centred on cx,cy in a size x size square, over whatever is there.
// ms: time since the clip started. level: 0..100, microphone level or battery percentage.
// smooth: edge quality, 4 (best), 2 or 1 (fastest).
// flat: a colour 0xRRGGBB draws the whole clip as one silhouette in that colour, -1 draws it normally.
// Call it from one task only.
void wickDraw(const WickTarget& t, int cx, int cy, int size, Clip clip, uint32_t ms, int level = 0,
              WickHat hat = WickHat::None, int smooth = 4, int32_t flat = -1);
