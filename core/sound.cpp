#include "sound.h"

#include <algorithm>

SoundLevel evenOut(Sound& sound) {
  SoundLevel l;
  uint32_t count[256] = {}, total = 0;
  for (auto& b : sound) {
    auto* s = (const int16_t*)b.data();
    for (size_t i = 0; i < b.size() / 2; i++, total++) {
      int v = std::min(32767, std::abs((int)s[i]));
      count[v >> 7]++;
      l.cut += v >= 32700;
    }
  }
  int top = 255;
  for (uint32_t above = 0; top > 0 && (above += count[top]) <= total / 500;) top--;
  l.peak = top * 128 + 127;
  l.gain = std::clamp(20000.0f / l.peak, 1.0f, 8.0f);
  if (l.gain < 1.1f) l.gain = 1;
  if (l.gain == 1) return l;
  for (auto& b : sound) {
    auto* s = (int16_t*)b.data();
    for (size_t i = 0; i < b.size() / 2; i++) s[i] = (int16_t)std::clamp(s[i] * l.gain, -32767.0f, 32767.0f);
  }
  return l;
}
