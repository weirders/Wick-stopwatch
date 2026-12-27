#include "sound_trim.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <vector>

// Brings speech to the loudness that the small speaker can just take. Slow enough to leave the melody of a sentence, and quick
// enough to lift a word that was said softer or further away.
static void evenLoudness(int16_t* s, size_t n, uint32_t rate) {
  // The speaker cannot make tones this low, so they would only take room.
  const float w = 2 * (float)M_PI * 180 / rate, a = sinf(w) / 1.414f, a0 = 1 + a;
  const float b0 = (1 + cosf(w)) / 2 / a0, b1 = -(1 + cosf(w)) / a0, a1 = -2 * cosf(w) / a0, a2 = (1 - a) / a0;
  std::vector<float> x(n);
  float x1 = s[0], x2 = s[0], y1 = 0, y2 = 0;
  for (size_t i = 0; i < n; i++) {
    const float y = b0 * s[i] + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
    x2 = x1, x1 = s[i], y2 = y1, y1 = y;
    x[i] = y;
  }
  const size_t part = rate / 100;  // 10 ms
  const size_t parts = (n + part - 1) / part;
  std::vector<float> loud(parts);
  for (size_t p = 0; p < parts; p++) {
    float sum = 0;
    const size_t end = std::min(n, (p + 1) * part);
    for (size_t i = p * part; i < end; i++) sum += x[i] * x[i];
    loud[p] = sqrtf(sum / (end - p * part));
  }
  // Up at once and down in about a quarter of a second, from both sides, so a word does not start too loud.
  std::vector<float> back = loud;
  for (size_t p = 1; p < parts; p++) loud[p] = std::max(loud[p], loud[p - 1] * 0.96f);
  for (size_t p = parts - 1; p-- > 0;) back[p] = std::max(back[p], back[p + 1] * 0.85f);
  for (size_t p = 0; p < parts; p++) loud[p] = std::max(loud[p], back[p]);
  std::vector<float> sorted = loud;
  std::sort(sorted.begin(), sorted.end());
  const float voice = std::max(sorted[parts * 3 / 4], 1.0f);
  constexpr float target = 9500, most = 120;
  auto gain = [&](size_t p) { return std::min(target / std::max(loud[std::min(p, parts - 1)], voice / 4), most); };  // pauses stay soft
  for (size_t i = 0; i < n; i++) {
    const float at = std::max(0.0f, i / (float)part - 0.5f), between = at - floorf(at);
    float v = x[i] * (gain((size_t)at) * (1 - between) + gain((size_t)at + 1) * between);
    if (const float over = fabsf(v) - 18000; over > 0) v = copysignf(18000 + 13500 * tanhf(over / 13500), v);  // round off the peaks
    s[i] = (int16_t)v;
  }
}

size_t trimSpeech(int16_t* s, size_t n, uint32_t rate) {
  const size_t part = rate / 50;  // 20 ms
  std::vector<float> loud(n / part);
  for (size_t p = 0; p < loud.size(); p++) {
    float mean = 0, sum = 0;
    for (size_t i = 0; i < part; i++) mean += s[p * part + i];
    mean /= part;
    for (size_t i = 0; i < part; i++) sum += (s[p * part + i] - mean) * (s[p * part + i] - mean);
    loud[p] = sqrtf(sum / part);
  }
  if (loud.size() < 10) return 0;
  std::vector<float> sorted = loud;
  std::sort(sorted.begin(), sorted.end());
  const float quiet = sorted[sorted.size() / 10], top = sorted[sorted.size() * 97 / 100];
  if (top < 60) return 0;  // a silent room
  // Somebody who speaks from the first to the last moment leaves no silence to compare with, so the top counts too.
  const float limit = std::clamp(quiet * 3, top * 0.05f, top * 0.25f);
  size_t from = 0, to = loud.size();
  // Speech lasts. A single thump, such as what is left of a button, does not count.
  auto lasts = [&](size_t a) { return std::count_if(loud.begin() + a, loud.begin() + a + 4, [&](float v) { return v >= limit; }) >= 3; };
  while (from + 4 < to && !lasts(from)) from++;
  while (to > from + 4 && !lasts(to - 4)) to--;
  if (to - from < 5) return 0;
  from -= std::min<size_t>(from, 5);  // the soft start and end of a word
  to = std::min(to + 8, loud.size());
  n = (to - from) * part;
  memmove(s, s + from * part, n * 2);

  evenLoudness(s, n, rate);
  const size_t fade = std::min<size_t>(part, n / 2);  // no click at the ends
  for (size_t i = 0; i < n; i++) {
    const float edge = std::min(1.0f, std::min(i, n - 1 - i) / (float)fade);
    s[i] = (int16_t)(s[i] * edge);
  }
  return n;
}
