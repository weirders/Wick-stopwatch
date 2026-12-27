// Wick's own screen, 466 x 466: he himself, three needs that are also buttons, his snacks and the moth game.
#pragma once
#include <math.h>
#include <stdio.h>

#include "avatar.h"
#include "pet.h"

namespace petroom {
constexpr uint32_t kText = 0xFFF6EA, kDim = 0xB3A3A8, kRing = 0x4B3846, kButton = 0x2A1C27;
constexpr uint32_t kLow = 0xFF9D2E, kNeed[3] = {0xFFD95C, 0xB79BFF, 0xFF7D8B};
inline uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

inline void heart(M5Canvas& c, float x, float y, float s, uint32_t color) {
  c.fillSmoothCircle((int)(x - 4.2f * s), (int)(y - 2 * s), (int)(4.6f * s), rgb(color));
  c.fillSmoothCircle((int)(x + 4.2f * s), (int)(y - 2 * s), (int)(4.6f * s), rgb(color));
  c.fillTriangle((int)(x - 8.4f * s), (int)y, (int)(x + 8.4f * s), (int)y, (int)x, (int)(y + 9 * s), rgb(color));
}

// A ring of dots that shows 0..100, from the top, clockwise.
inline void ring(M5Canvas& c, int x, int y, int r, float level, uint32_t color) {
  constexpr int n = 28;
  for (int i = 0; i < n; i++) {
    const float a = 6.2832f * i / n;
    const bool on = i * 100 < level * n;
    c.fillSmoothCircle((int)lroundf(x + r * sinf(a)), (int)lroundf(y - r * cosf(a)), on ? 4 : 2, rgb(on ? color : kRing));
  }
}
}  // namespace petroom

// text(string, x, y, maxWidth, size, colour): centred on x, y. size 0: small, 1: medium, 2: large. colour: 0xRRGGBB.
template <class Text>
void drawPetRoom(M5Canvas& c, const Pet& pet, uint32_t ms, Text&& text) {
  using namespace petroom;
  char b[48];
  const uint32_t t = ms - pet.clipAt();
  if (pet.room() == Pet::Room::Game) {
    drawClip(c, 233, 235, 190, pet.clip(), t);
    float x, y;
    pet.moth(ms, x, y);
    drawClip(c, (int)x, (int)y, 104, Clip::Moth, ms);
    for (int i = 0; i < Pet::kMoths; i++) c.fillSmoothCircle(233 + (i - 2) * 24, 44, i < pet.caught() ? 8 : 5, rgb(i < pet.caught() ? kNeed[1] : kRing));
    snprintf(b, sizeof b, "%d", (int)(pet.gameLeft(ms) + 999) / 1000);
    text(b, 233, 398, 100, 1, kDim);
    text("Tap the moth", 233, 428, 200, 0, kDim);
    return;
  }
  // back
  c.drawWideLine(226, 32, 233, 25, 2, rgb(kDim));
  c.drawWideLine(233, 25, 240, 32, 2, rgb(kDim));
  drawClip(c, 233, 143, 200, pet.clip(), t);
  text(pet.roomLine(), 233, 251, 370, 1, kText);
  static constexpr Clip snacks[] = {Clip::ItemMarshmallow, Clip::ItemHoney, Clip::ItemMatch};
  const bool eat = pet.room() == Pet::Room::Snacks;
  for (int i = 0; i < 3; i++) {
    const int x = Pet::kButtonX[i], y = Pet::kButtonY[i];
    c.fillSmoothCircle(x, y, Pet::kButtonR - 8, rgb(kButton));
    if (eat) {
      drawClip(c, x, y, 62, snacks[i], 0);
      if (pet.knowsFavourite() && (int)pet.favourite() == i) heart(c, x + 28, y - 28, 1.2f, kNeed[2]);
      continue;
    }
    const float level = pet.need((Need)i);
    ring(c, x, y, Pet::kButtonR, level, level < 30 ? kLow : kNeed[i]);
    if (i == 0) drawClip(c, x, y, 54, Clip::ItemMarshmallow, 0);
    else if (i == 1) drawClip(c, x, y, 66, Clip::Moth, 100);
    else heart(c, x, y, 2.1f, kNeed[2]);
  }
  if (eat) return;
  static const char* const natures[] = {"Little", "Cuddly", "Playful", "Foodie"};
  snprintf(b, sizeof b, "%s Wick, day %d", natures[(int)pet.nature()], pet.days());
  text(b, 233, 423, 240, 0, kDim);
  for (int i = 0; i < 5; i++) heart(c, 233 + (i - 2) * 22, 445, 0.75f, i <= pet.friendship() ? kNeed[2] : kRing);
}
