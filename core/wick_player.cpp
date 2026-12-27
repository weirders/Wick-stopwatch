#include "wick_player.h"

#include <math.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include <esp_attr.h>
#define BIG_RAM EXT_RAM_BSS_ATTR  // PSRAM: slower, but Bluetooth needs the internal memory
#else
#define BIG_RAM
#endif

// The picture is made in bands of a few rows. Each band is built in a small buffer in fast internal memory and
// copied to the canvas once, because the canvas itself is in slow PSRAM.
namespace {
constexpr int kBand = 8, kMaxWidth = 466, kMaxPasses = 4, kMaxCross = 40;

const uint8_t* const blob = reinterpret_cast<const uint8_t*>(wickAnim);
inline uint16_t u16(uint32_t o) { return *reinterpret_cast<const uint16_t*>(blob + o); }
inline uint32_t u32(uint32_t o) { return *reinterpret_cast<const uint32_t*>(blob + o); }
inline const int16_t* i16(uint32_t o) { return reinterpret_cast<const int16_t*>(blob + o); }

struct Mat { float a, b, c, d, e, f; };
struct Pt { int16_t x, y; };                             // 1/16 pixel
struct Item { int16_t y0, y1; uint16_t rgb; uint8_t alpha; uint32_t shape; uint16_t first; };

BIG_RAM Mat world[kWickMaxGroups];
float groupAlpha[kWickMaxGroups];
BIG_RAM Item items[kWickMaxItems];
BIG_RAM Pt points[kWickMaxPoints];
uint16_t band[kBand * kMaxWidth];
int32_t cover[kMaxWidth + 2];
int32_t cross[kBand * kMaxPasses][kMaxCross];           // x in 1/256 pixel, times 2, plus 1 when going down
uint8_t crossCount[kBand * kMaxPasses];

inline Mat operator*(const Mat& m, const Mat& n) {
  return {m.a * n.a + m.c * n.b, m.b * n.a + m.d * n.b, m.a * n.c + m.c * n.d,
          m.b * n.c + m.d * n.d, m.a * n.e + m.c * n.f + m.e, m.b * n.e + m.d * n.f + m.f};
}

inline uint16_t swap16(uint16_t v) { return (uint16_t)(v << 8 | v >> 8); }

inline uint16_t mix(uint16_t under, uint32_t over, uint32_t a) {  // over: already spread out, a: 0..32
  uint32_t u = (under | (uint32_t)under << 16) & 0x07E0F81F;
  u = (u + (((over - u) * a) >> 5)) & 0x07E0F81F;
  return (uint16_t)(u | u >> 16);
}

// The moment t (0..1) of a track: 6 matrix values and the opacity.
void sample(uint32_t off, float t, Mat& m, float& alpha) {
  static const float scale[7] = {1 / 4096.0f, 1 / 4096.0f, 1 / 4096.0f, 1 / 4096.0f, 1 / 32.0f, 1 / 32.0f, 1 / 256.0f};
  const int16_t* p = i16(off);
  int mask = p[0], n = p[1];
  float v[7];
  for (int i = 0; i < 7; i++) v[i] = p[2 + i];
  if (mask) {
    int stride = __builtin_popcount(mask);
    float at = t * n;
    int k = (int)at;
    if (k >= n) k = n - 1;
    float f = at - k;
    const int16_t* q = p + 9 + k * stride;
    for (int i = 0, j = 0; i < 7; i++)
      if (mask >> i & 1) {
        v[i] = q[j] + (q[j + stride] - q[j]) * f;
        j++;
      }
  }
  m = {v[0] * scale[0], v[1] * scale[1], v[2] * scale[2], v[3] * scale[3], v[4] * scale[4], v[5] * scale[5]};
  alpha = v[6] * scale[6];
}

// Fills one shape in the rows y0..y0+rows of the band. x is relative to the band's left edge.
void fill(const Item& it, int y0, int rows, int width, int passes) {
  int top = it.y0 > y0 ? it.y0 : y0, bottom = it.y1 < y0 + rows ? it.y1 : y0 + rows;
  if (top >= bottom) return;
  const int step = 16 / passes, half = step / 2;  // heights in 1/16 pixel
  int first = (top - y0) * passes, last = (bottom - y0) * passes;
  memset(crossCount + first, 0, last - first);
  const int bandTop = y0 * 16;
  int rings = u16(it.shape);
  const Pt* p = points + it.first;
  for (int r = 0; r < rings; r++) {
    int n = u16(it.shape + 2 + r * 2);
    Pt a = p[n - 1];
    for (int i = 0; i < n; i++) {
      Pt b = p[i];
      if (a.y != b.y) {
        bool down = a.y < b.y;
        const Pt &hi = down ? a : b, &lo = down ? b : a;
        // sample rows lie at bandTop + half + s * step
        int s0 = hi.y - bandTop - half, s1 = lo.y - bandTop - half;
        s0 = s0 <= 0 ? 0 : (s0 + step - 1) / step;
        s1 = s1 <= 0 ? 0 : (s1 + step - 1) / step;
        if (s0 < first) s0 = first;
        if (s1 > last) s1 = last;
        if (s0 < s1) {
          int32_t slope = ((int32_t)(lo.x - hi.x) * 65536) / (lo.y - hi.y);  // 16.16 per 1/16 pixel
          int32_t x = hi.x * 16 + (int32_t)(((int64_t)slope * (bandTop + half + s0 * step - hi.y)) >> 12);
          int32_t dx = (int32_t)(((int64_t)slope * step) >> 12);
          for (int s = s0; s < s1; s++, x += dx)
            if (crossCount[s] < kMaxCross) cross[s][crossCount[s]++] = x * 2 + down;
        }
      }
      a = b;
    }
    p += n;
  }
  const uint32_t over = (it.rgb | (uint32_t)it.rgb << 16) & 0x07E0F81F;
  const int32_t limit = width << 8, full = 256 * passes;
  for (int y = top; y < bottom; y++) {
    int left = width, right = -1;
    for (int s = (y - y0) * passes, e = s + passes; s < e; s++) {
      int32_t* c = cross[s];
      int n = crossCount[s];
      for (int i = 1; i < n; i++) {  // few crossings, nearly sorted
        int32_t v = c[i];
        int j = i - 1;
        for (; j >= 0 && c[j] > v; j--) c[j + 1] = c[j];
        c[j + 1] = v;
      }
      int wind = 0;
      for (int i = 0; i + 1 < n; i++) {
        wind += c[i] & 1 ? 1 : -1;
        if (!wind) continue;
        int32_t a = c[i] >> 1, b = c[i + 1] >> 1;
        if (a < 0) a = 0;
        if (b > limit) b = limit;
        if (a >= b) continue;
        int ia = a >> 8, ib = b >> 8, fa = a & 255, fb = b & 255;
        cover[ia] += 256 - fa;
        cover[ia + 1] += fa;
        cover[ib] -= 256 - fb;
        cover[ib + 1] -= fb;
        if (ia < left) left = ia;
        if (ib > right) right = ib;
      }
    }
    if (right < 0) continue;
    uint16_t* row = band + (y - y0) * width;
    int32_t sum = 0;
    if (right > width - 1) right = width - 1;
    for (int x = left; x <= right; x++) {
      sum += cover[x];
      cover[x] = 0;
      if (sum <= 0) continue;
      if (it.alpha == 255 && sum >= full) {
        row[x] = it.rgb;
      } else {
        uint32_t a = ((uint32_t)sum * it.alpha / full * 32 + 128) / 255;
        if (a) row[x] = mix(row[x], over, a);
      }
    }
    cover[right + 1] = 0;
    if (right + 2 <= width + 1) cover[right + 2] = 0;
  }
}
}  // namespace

WickInfo wickInfo(Clip clip) {
  uint32_t c = u32(u32(20) + (uint32_t)clip * 4);
  return {u16(c + 2), (u16(c) & 1) != 0};
}

void wickDraw(const WickTarget& target, int cx, int cy, int size, Clip clip, uint32_t ms, int level, WickHat hat, int smooth,
              int32_t flat) {
  if (clip >= Clip::Count || !target.pixels || size < 8) return;
  const int passes = smooth >= 4 ? 4 : smooth >= 2 ? 2 : 1;
  const uint32_t colors = u32(12), shapes = u32(16), c = u32(u32(20) + (uint32_t)clip * 4);
  const uint32_t length = u16(c + 2);
  const bool loop = u16(c) & 1;
  const float t = loop ? (float)(ms % length) / length : ms >= length ? 1.0f : (float)ms / length;
  const int nGroups = u16(c + 4), nItems = u16(c + 6);
  const float lv = (level < 0 ? 0 : level > 100 ? 100 : level) / 100.0f;

  int x0 = cx - size / 2, x1 = x0 + size, y0 = cy - size / 2, y1 = y0 + size;
  const float z = size / 240.0f;
  const Mat view = {z, 0, 0, z, (float)(x0 < 0 ? x0 : 0), (float)y0};  // x counts from the left edge of the band
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > target.width) x1 = target.width;
  if (y1 > target.height) y1 = target.height;
  if (x1 - x0 > kMaxWidth) x1 = x0 + kMaxWidth;
  const int width = x1 - x0;
  if (width <= 0 || y0 >= y1) return;

  uint32_t g = c + 8;
  for (int i = 0; i < nGroups; i++, g += 16) {
    int parent = u16(g), cond = u16(g + 2) & 255, mode = u16(g + 2) >> 8;
    uint32_t track = u32(g + 12);
    Mat m = {1, 0, 0, 1, 0, 0};
    float a = 1;
    if (track) sample(track, t, m, a);
    if (mode) {  // follows the level: 1 grows around a point, 2 fills up from it
      const int16_t* l = i16(g + 4);
      float k = l[0] / 256.0f, px = l[1] / 32.0f, py = l[2] / 32.0f;
      float sx = mode == 1 ? 1 + k * lv : 1, sy = mode == 1 ? sx : lv;
      m = m * Mat{sx, 0, 0, sy, px - px * sx, py - py * sy};
    }
    if (cond && cond != (int)hat) a = 0;
    bool root = parent == 0xFFFF;
    world[i] = (root ? view : world[parent]) * m;
    groupAlpha[i] = (root ? 1 : groupAlpha[parent]) * a;
  }

  // Place all shapes, and remember which rows each of them needs.
  int used = 0, count = 0;
  for (int i = 0; i < nItems; i++, g += 6) {
    int grp = u16(g);
    uint32_t look = u16(g + 4);
    int alpha = (int)(groupAlpha[grp] * (look >> 8) + 0.5f);
    if (alpha <= 3) continue;
    if (flat >= 0) {  // silhouette: leave out what is faint, such as glows
      if (alpha < 128) continue;
      alpha = 255;
    }
    const uint32_t s = u32(shapes + u16(g + 2) * 4);
    int rings = u16(s), n = 0;
    for (int r = 0; r < rings; r++) n += u16(s + 2 + r * 2);
    if (used + n > kWickMaxPoints) break;
    const int16_t* q = i16(s + 2 + rings * 2);
    const Mat w = world[grp];
    const float a = w.a * 0.5f, b = w.b * 0.5f, cc = w.c * 0.5f, d = w.d * 0.5f, e = w.e * 16 + 0.5f, f = w.f * 16 + 0.5f;
    int lo = 32767, hi = -32768;
    for (int k = 0; k < n; k++, q += 2) {
      float x = a * q[0] + cc * q[1] + e, y = b * q[0] + d * q[1] + f;
      x = x < -16000 ? -16000 : x > 16000 ? 16000 : x;
      y = y < -16000 ? -16000 : y > 16000 ? 16000 : y;
      int iy = (int)floorf(y);
      points[used + k] = {(int16_t)floorf(x), (int16_t)iy};
      if (iy < lo) lo = iy;
      if (iy > hi) hi = iy;
    }
    int top = lo >> 4, bottom = (hi >> 4) + 1;
    if (bottom <= y0 || top >= y1) continue;
    uint32_t rgb = flat >= 0 ? (uint32_t)flat : u32(colors + (look & 255) * 4);
    items[count++] = {(int16_t)top, (int16_t)bottom, (uint16_t)((rgb >> 8 & 0xF800) | (rgb >> 5 & 0x07E0) | (rgb >> 3 & 0x1F)),
                      (uint8_t)alpha, s, (uint16_t)used};
    used += n;
  }

  for (int y = y0; y < y1; y += kBand) {
    int rows = y1 - y < kBand ? y1 - y : kBand;
    bool any = false;
    for (int i = 0; i < count && !any; i++) any = items[i].y0 < y + rows && items[i].y1 > y;
    if (!any) continue;
    for (int r = 0; r < rows; r++) {
      const uint16_t* from = target.pixels + (y + r) * target.width + x0;
      uint16_t* to = band + r * width;
      if (target.swapped) for (int x = 0; x < width; x++) to[x] = swap16(from[x]);
      else memcpy(to, from, width * 2);
    }
    for (int i = 0; i < count; i++)
      if (items[i].y0 < y + rows && items[i].y1 > y) fill(items[i], y, rows, width, passes);
    for (int r = 0; r < rows; r++) {
      const uint16_t* from = band + r * width;
      uint16_t* to = target.pixels + (y + r) * target.width + x0;
      if (target.swapped) for (int x = 0; x < width; x++) to[x] = swap16(from[x]);
      else memcpy(to, from, width * 2);
    }
  }
}
