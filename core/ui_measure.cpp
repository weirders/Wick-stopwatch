// The page for measuring: a spirit level, and how strongly a machine shakes.
#include <math.h>

#include <algorithm>

#include "fonts_data.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static constexpr int kVialY = 142, kVialR = 104, kBubble = 27;
static constexpr int kSideX = 170, kSideR = 34;                     // the two round buttons next to the vial
static constexpr float kLevelled = 0.25f, kUnlevelled = 0.45f;      // degrees
static constexpr int kBarsLow = 286, kBarsHigh = 176;               // the picture of the frequencies
static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

void Ui::sensorsFor(int p) {
  if (p != Measure || !motion) {
    level.stop();
    shake.stop();
    return;
  }
  measureFrom_ = plat::ms();
  if (shaking_) level.stop(), shake.start();
  else shake.stop(), level.start();
}

void Ui::watchMeasure() {
  if (page_ != Measure || !motion) return;
  const uint32_t now = plat::ms();
  if (shaking_) {
    if (shake.work()) dirty_ = true;
    return;
  }
  const Level::Step step = level.step();
  if (step == Level::Step::Done && !calibratedAt_) {
    calibratedAt_ = std::max<uint32_t>(now, 1);
    levelSet();
    buzz(60);
  }
  if (step != Level::Step::None) return void(wasLevel_ = false);
  const float tilt = level.reading().tilt;
  if (fabsf(tilt - tiltShown_) > 0.07f) tiltShown_ = roundf(tilt * 10) / 10;
  // The buzz shakes the watch as well, so it comes once, and not again while the bubble trembles around the middle.
  if (wasLevel_ ? tilt > kUnlevelled : tilt < kLevelled) {
    if (wasLevel_) wasLevel_ = false, levelAt_ = 0;
    else if (!levelAt_) levelAt_ = std::max<uint32_t>(now, 1);
    else if (now - levelAt_ > 400) wasLevel_ = true, buzz(40);
  } else if (!wasLevel_) {
    levelAt_ = 0;
  }
}

void Ui::drawMeasure() {
  if (!motion) {
    drawClip(c_, C, 170, 200, Clip::Error, plat::ms());
    text("No motion sensor found", C, 306, 390, Medium, theme::warn);
  } else if (shaking_) {
    drawShake();
  } else if (level.step() != Level::Step::None) {
    drawCalibration();
  } else {
    drawLevel();
  }
  drawDots();
}

void Ui::drawLevel() {
  const Level::Reading r = level.reading();
  const uint32_t color = wasLevel_ ? theme::people[2] : r.tilt < 2 ? theme::accent : theme::warn;
  c_.fillSmoothCircle(C, kVialY, kVialR, rgb(theme::card));
  // Near the middle a degree is wide, further out it is narrow: 45 degrees still fit.
  auto place = [](float deg) { return (kVialR - kBubble - 3) * std::min(1.0f, sqrtf(fabsf(deg) / 30)) * (deg < 0 ? -1 : 1); };
  if (r.flat) {
    c_.drawFastHLine(C - kVialR + 8, kVialY, 2 * kVialR - 16, rgb(theme::line));
    c_.drawFastVLine(C, kVialY - kVialR + 8, 2 * kVialR - 16, rgb(theme::line));
    const float far = hypotf(r.x, r.y), out = far > 0 ? place(far) / far : 0;
    const int x = C + (int)lroundf(r.x * out), y = kVialY + (int)lroundf(r.y * out);  // a bubble goes to the high side
    c_.fillSmoothCircle(x, y, kBubble, rgb(color));
    c_.fillSmoothCircle(x - 9, y - 9, 5, rgb(theme::text));
    for (int i = 0; i < 2; i++) c_.drawCircle(C, kVialY, kBubble + 4 + i, rgb(theme::text));
  } else {  // a wall or a post: only leaning to the front or the back can be told
    c_.fillSmoothRoundRect(C - 5, kVialY - kVialR + 12, 10, 2 * kVialR - 24, 5, rgb(theme::line));
    const int y = kVialY - (int)lroundf(place(r.lean));
    c_.fillSmoothRoundRect(C - 64, y - 13, 128, 26, 13, rgb(color));
    for (int side : {-1, 1}) c_.fillSmoothRoundRect(C + side * 82 - 12, kVialY - 2, 24, 4, 2, rgb(theme::text));
  }
  for (int side : {-1, 1}) {
    c_.fillSmoothCircle(C + side * kSideX, kVialY, kSideR, rgb(side < 0 && r.set ? theme::cardOn : theme::card));
    text(side < 0 ? ICON_TARGET : ICON_VIBRATE, C + side * kSideX, kVialY, 60, Icon, side < 0 && r.set ? theme::accent : theme::text);
  }
  char b[24];
  snprintf(b, sizeof b, "%.1f°", tiltShown_);
  text(b, C + 12, 292, 400, Large, wasLevel_ ? color : theme::text);
  const char* how = wasLevel_ ? r.set ? "The same" : r.flat ? "Level" : "Upright" : r.flat ? "" : r.lean > 0 ? "Leans back" : "Leans forward";
  if (tiltShown_ < 20 && !wasLevel_) snprintf(b, sizeof b, r.flat ? "%.0f mm per metre" : "%.0f mm/m", tanf(tiltShown_ * (float)M_PI / 180) * 1000);
  else b[0] = 0;
  text(*how && *b ? std::string(how) + ", " + b : *how ? how : b, C, 356, 370, Medium, wasLevel_ ? color : theme::dim);
  text(r.set ? "Compared with where it was" : level.calibrated() ? "Calibrate again" : "Tap here to calibrate", C, 396, 290, Small, r.set || level.calibrated() ? theme::faint : theme::accent);
}

void Ui::drawCalibration() {
  const Level::Step s = level.step();
  const bool busy = s == Level::Step::First || s == Level::Step::Second;
  drawClip(c_, C, 120, 160, busy ? Clip::Waiting : s == Level::Step::Turn ? Clip::Ask : s == Level::Step::Done ? Clip::Friends : Clip::Error, plat::ms() - (s == Level::Step::Done ? calibratedAt_ : 0));
  const char *a = "Don't touch me", *b = "I feel which way is down";
  if (s == Level::Step::Turn) a = "Turn me half a turn", b = "on the same spot, like a clock hand";
  if (s == Level::Step::Done) a = "Now I am exact", b = "I will remember it";
  if (s == Level::Step::Moved) a = "Something moved", b = "Lay me flat on a firm table";
  if (s == Level::Step::NotTurned) a = "That was no half turn", b = "The bottom has to come to the top";
  text(a, C, 236, 400, Medium, theme::text);
  text(b, C, 272, 390, Small, theme::dim);
  if (s == Level::Step::Turn) drawButtons("Stop", "Done", theme::accent);
  else if (s == Level::Step::Moved || s == Level::Step::NotTurned) drawButtons("Stop", "Again", theme::accent);
  else drawButtons(busy ? "Stop" : "Good", nullptr, 0);
}

void Ui::drawShake() {
  const Shake::Reading& r = shake.reading();
  for (int side : {-1, 1}) {
    c_.fillSmoothCircle(C + side * kSideX, kVialY, kSideR, rgb(side < 0 && shakeBefore > 0 ? theme::cardOn : theme::card));
    text(side < 0 ? ICON_TARGET : ICON_SPIRIT_LEVEL, C + side * kSideX, kVialY, 60, Icon, side < 0 && shakeBefore > 0 ? theme::accent : theme::text);
  }
  if (!r.ready) {
    const bool dead = plat::ms() - measureFrom_ > 4000;
    drawClip(c_, C, 142, 190, dead ? Clip::Error : Clip::Waiting, plat::ms());
    text(dead ? "The motion sensor does not answer" : "Feeling...", C, 292, 420, Medium, dead ? theme::warn : theme::text);
    return;
  }
  // The limits for small machines, up to 15 kW, of ISO 10816-1.
  const int grade = r.speed < 0.71f ? 0 : r.speed < 1.8f ? 1 : r.speed < 4.5f ? 2 : 3;
  static constexpr uint32_t kColors[] = {theme::people[2], theme::people[2], theme::accent, theme::bad};
  static const char* const kWords[] = {"Smooth", "Fine", "Rough", "Too much"};
  const bool nothing = r.speed < 0.25f;
  char b[48];
  snprintf(b, sizeof b, r.speed < 9.95f ? "%.1f" : "%.0f", r.speed);
  text(b, C, 112, 250, Large, nothing ? theme::dim : kColors[grade]);
  text("mm/s", C, 166 - 2, 120, Small, theme::dim);
  const float wide = 300.0f / Shake::kBars;
  for (int i = 0; i < Shake::kBars; i++) {
    const int h = 4 + (int)(r.bars[i] * (kBarsLow - kBarsHigh - 8));
    c_.fillSmoothRoundRect((int)(C - 150 + i * wide), kBarsLow - h, (int)wide - 2, h, 2, rgb(r.bars[i] > 0.7f ? theme::accent : theme::line));
  }
  text("10", C - 150, kBarsLow + 14, 60, Small, theme::faint);
  text("80", C, kBarsLow + 14, 60, Small, theme::faint);
  text("650 Hz", C + 150, kBarsLow + 14, 90, Small, theme::faint);
  std::string line = nothing ? "Hardly anything" : kWords[grade];
  if (shakeBefore > 0) {
    const float change = (r.speed - shakeBefore) / shakeBefore * 100;
    if (fabsf(change) < 10) line = "The same as before";
    else snprintf(b, sizeof b, "%.0f%% %s than before", fabsf(change), change < 0 ? "less" : "more"), line = b;
    if (change > 400) snprintf(b, sizeof b, "%.0f times as much", r.speed / shakeBefore), line = b;
  }
  text(line, C, 338, 390, Medium, shakeBefore > 0 ? r.speed < shakeBefore * 0.9f ? theme::people[2] : r.speed > shakeBefore * 1.1f ? theme::warn : theme::text : theme::text);
  if (r.hz > 0) snprintf(b, sizeof b, "%.1f Hz, %.0f turns a minute", r.hz, r.hz * 60);
  else snprintf(b, sizeof b, nothing ? "Stick me to the machine" : "No single speed stands out");
  text(b, C, 372, 350, Small, theme::dim);
  if (shakeBefore > 0) snprintf(b, sizeof b, "Before: %.1f mm/s", shakeBefore);
  else snprintf(b, sizeof b, "Left button: keep this");
  text(b, C, 402, 280, Small, theme::faint);
}

void Ui::measureMain() {
  dirty_ = true;
  if (!motion) return;
  if (shaking_) {
    if (shakeBefore > 0) shakeBefore = 0;
    else if (shake.reading().ready) shakeBefore = std::max(shake.reading().speed, 0.1f);
    else return;
    shakeKept();
    buzz(25);
    return;
  }
  switch (level.step()) {
    case Level::Step::None: level.zero(!level.reading().set); break;
    case Level::Step::Turn: level.turned(); break;
    case Level::Step::Moved:
    case Level::Step::NotTurned: level.calibrate(); break;
    default: level.endCalibration();
  }
  buzz(25);
}

void Ui::tapMeasure(int x, int y) {
  if (!motion) return;
  dirty_ = true;
  const Level::Step s = level.step();
  if (!shaking_ && s != Level::Step::None) {
    const int button = buttonAt(x, y);
    const bool two = s == Level::Step::Turn || s == Level::Step::Moved || s == Level::Step::NotTurned;
    if (two && button > 0) measureMain();
    else if (two ? button < 0 : abs(y - 370) < 42 && abs(x - C) < 90) level.endCalibration(), buzz(25);
    return;
  }
  if (hypotf(x - C + kSideX, y - kVialY) < kSideR + 18) return measureMain();
  if (hypotf(x - C - kSideX, y - kVialY) < kSideR + 18) {
    shaking_ = !shaking_;
    sensorsFor(page_);
    buzz(25);
  } else if (!shaking_ && y > 376 && y < 424 && !level.reading().set) {
    calibratedAt_ = 0;
    level.calibrate();
  }
}
