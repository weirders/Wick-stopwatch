// The page with the alarm clock. A list of the alarms, and one of them opened to set it and give it a spoken message.
#include <math.h>
#include <stdio.h>
#include <time.h>

#include <algorithm>

#include "fonts_data.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static constexpr int kPlusY = 408, kTrashY = 88, kTimeY = 156, kDaysY = 224, kDayStep = 41, kDayR = 18, kNoteY = 280;
static constexpr int kRowH = 82, kRowStep = 90;

using Voice = VoiceBox::State;

static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

static std::string clockOf(int hour, int minute) {
  char b[8];
  snprintf(b, sizeof b, "%d:%02d", hour, minute);
  return b;
}

static std::string clockOf(int64_t t) {
  const time_t v = t;
  tm l;
  localtime_r(&v, &l);
  return clockOf(l.tm_hour, l.tm_min);
}

static std::string daysText(int days) {
  static const char* names[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
  if (!days) return "Once";
  if (days == 127) return "Every day";
  if (days == 31) return "Weekdays";
  if (days == 96) return "Weekend";
  std::string s;
  for (int i = 0; i < 7; i++)
    if (days & 1 << i) s += (s.empty() ? "" : " ") + std::string(names[i]);
  return s;
}

static std::string awayText(int64_t s) {
  const int64_t m = (s + 59) / 60;
  if (m < 60) return "in " + std::to_string(m) + " min";
  if (m < 24 * 60) return "in " + std::to_string(m / 60) + " h " + std::to_string(m % 60) + " min";
  return "in " + std::to_string((m + 720) / 1440) + (m < 36 * 60 ? " day" : " days");
}

void Ui::drawAlarms() {
  if (alarmOpen_ >= 0) return drawOneAlarm();
  const int n = alarms.count();
  if (!n) {
    drawClip(c_, C, 180, 190, Clip::Asleep, plat::ms() % 60000);
    text("No alarms yet", C, 300, 380, Medium, theme::text);
    text(dev_.clockValid ? "Tap to make one" : "The clock is not set yet", C, 334, 380, Small, theme::dim);
  }
  int y = 222 - (n * kRowStep - 8) / 2;
  const int64_t now = time(nullptr);
  for (int i = 0; i < Alarms::kMax; i++) {
    const Alarms::Alarm& a = alarms.at(i);
    if (!a.used) continue;
    const int hw = n == 3 && y < 120 ? 192 : 200, mid = y + kRowH / 2;
    c_.fillSmoothRoundRect(C - hw, y, hw * 2, kRowH, kRowH / 2, rgb(a.on || a.again ? theme::cardOn : theme::card));
    text(clockOf(a.hour, a.minute), C - hw + 92, mid, 160, Digits, a.on ? theme::text : theme::faint);
    std::string under = daysText(a.days), more = a.again ? "again " + awayText(a.again - now) : a.on && a.next ? awayText(a.next - now).substr(3) : "off";
    text(under, C - hw + 174, mid - 13, 2 * hw - 264, Small, a.on ? theme::text : theme::dim, middle_left);
    text(more, C - hw + 174, mid + 13, 2 * hw - 264, Small, a.again ? theme::warn : a.on ? theme::accent : theme::faint, middle_left);
    const bool on = a.on || a.again;
    const int sx = C + hw - 88;
    c_.fillSmoothRoundRect(sx, mid - 19, 68, 38, 19, rgb(on ? theme::accent : theme::line));
    c_.fillSmoothCircle(on ? sx + 49 : sx + 19, mid, 14, rgb(on ? theme::ink : theme::dim));
    y += kRowStep;
  }
  if (n < Alarms::kMax) {
    c_.fillSmoothCircle(C, kPlusY, 27, rgb(theme::accent));
    text(ICON_PLUS, C, kPlusY, 60, Icon, theme::ink);
  }
  drawDots();
}

void Ui::tapAlarms(int x, int y) {
  if (alarmOpen_ >= 0) return tapOneAlarm(x, y);
  const int n = alarms.count();
  if (n < Alarms::kMax && (!n || hypotf(x - C, y - kPlusY) < 40)) return newAlarm();
  const int top = 222 - (n * kRowStep - 8) / 2, k = y < top ? -1 : (y - top) / kRowStep;
  if (k < 0 || k >= n) return;
  int i = -1;
  for (int j = 0, seen = 0; j < Alarms::kMax; j++)
    if (alarms.at(j).used && seen++ == k) i = j;
  if (x < C + 96) return openAlarm(i);
  const bool snoozing = alarms.at(i).again;
  alarms.stop(i);
  if (!snoozing) alarms.setOn(i, !alarms.at(i).on);  // one that snoozes is only ended, it rings again on its next day
  buzz(25);
}

void Ui::newAlarm() {
  if (!dev_.clockValid) {
    toast_ = "The clock is not set yet. It comes from the internet";
    toastUntil_ = plat::ms() + 3000;
    return;
  }
  const int i = alarms.add();
  if (i < 0) return;
  openAlarm(i);
  alarmFresh_ = true;
}

void Ui::openAlarm(int i) {
  alarmOpen_ = i;
  alarmField_ = 0;
  alarmFresh_ = false;
  trashAt_ = 0;
  timerRest_ = 0;
  dirty_ = true;
}

// Back to the list. A new alarm that was not changed in any way does not stay behind.
void Ui::closeAlarm() {
  if (alarmOpen_ < 0) return;
  const Voice v = voice_.state();
  if (v == Voice::Waking || v == Voice::Recording) voice_.stopRecording();
  if (v == Voice::Playing) voice_.hush();
  if (alarmFresh_) alarms.remove(alarmOpen_);
  alarmOpen_ = -1;
  alarmFresh_ = timerTurning_ = false;
  dirty_ = true;
}

void Ui::alarmDone() {
  const Alarms::Alarm a = alarms.at(alarmOpen_);
  if (!a.on) alarms.setOn(alarmOpen_, true);
  alarmFresh_ = false;
  buzz(30);
  closeAlarm();
}

void Ui::setAlarm(int minutes, int days) {
  alarms.set(alarmOpen_, minutes / 60, minutes % 60, days);
  alarmFresh_ = false;
  dirty_ = true;
}

void Ui::drawOneAlarm() {
  const Alarms::Alarm& a = alarms.at(alarmOpen_);
  drawTurnRing(alarmField_ ? a.minute * 6 : a.hour * 15, alarmField_ ? 12 : 24);
  const bool sure = trashAt_ && plat::ms() - trashAt_ < 3000;
  if (sure) text("Tap again to delete", C, kTrashY, 230, Small, theme::bad);
  else text(ICON_DELETE_OUTLINE, C, kTrashY, 60, Icon, theme::faint);
  for (int f = 0; f < 2; f++) {
    char b[8];
    snprintf(b, sizeof b, "%02u", (unsigned)(f ? a.minute : a.hour));
    drawDigits(b, kTimeY, f == alarmField_ ? theme::accent : theme::text, C + (f ? 56 : -56));
  }
  drawDigits(":", kTimeY - 4, theme::faint);
  static const char* names[] = {"M", "T", "W", "T", "F", "S", "S"};
  for (int d = 0; d < 7; d++) {
    const int x = C + (d - 3) * kDayStep;
    const bool on = a.days & 1 << d;
    c_.fillSmoothCircle(x, kDaysY, kDayR, rgb(on ? theme::accent : theme::card));
    text(names[d], x, kDaysY, 30, Small, on ? theme::ink : theme::dim);
  }
  const int64_t now = time(nullptr), next = Alarms::following(a.hour, a.minute, a.days, now);
  text(a.days ? daysText(a.days) : "Once, " + awayText(next - now), C, kDaysY + 32, 300, Small, theme::dim);
  const bool hearing = drawVoiceLine(kNoteY, a.message);
  drawLowButtons(hearing ? "Stop" : a.message ? "Redo" : "Record", "Done", theme::accent);
}

void Ui::tapOneAlarm(int x, int y) {
  const int i = alarmOpen_, button = lowButtonAt(x, y);
  const Alarms::Alarm& a = alarms.at(i);
  const Voice v = voice_.state();
  const bool hearing = v == Voice::Waking || v == Voice::Recording;
  if (hypotf(x - C, y - kTrashY) < 34) {
    const uint32_t now = plat::ms();
    if (!trashAt_ || now - trashAt_ > 3000) {
      trashAt_ = std::max<uint32_t>(now, 1);
      return;
    }
    alarmFresh_ = true;  // so it does not stay
    trashAt_ = 0;
    closeAlarm();
    buzz(40);
  } else if (button < 0) {
    if (hearing) voice_.stopRecording();
    else speak(Timers::kMax + i, 0);
  } else if (button > 0) {
    alarmDone();
  } else if (abs(y - kNoteY) < 20 && a.message) {
    if (v == Voice::Playing) voice_.hush();
    else if (v == Voice::Idle) voice_.play(Timers::kMax + i);
  } else if (abs(y - kDaysY) < 30 && abs(x - C) < kDayStep * 7 / 2) {
    setAlarm(a.hour * 60 + a.minute, a.days ^ 1 << (x - C + kDayStep * 7 / 2) / kDayStep);
    buzz(15);
  } else if (abs(y - kTimeY) < 40 && abs(x - C) < 130) {
    alarmField_ = x > C;
    timerRest_ = 0;
    buzz(15);
  }
}

void Ui::drawAlarmRings(int i) {
  const Alarms::Alarm& a = alarms.at(i);
  drawClip(c_, C, 112, 170, dev_.hour >= 4 && dev_.hour < 12 ? Clip::Morning : Clip::TimerDone, plat::ms() - ringSince_);
  const std::string now = clockOf((int64_t)time(nullptr));
  text(now, C, 238, 400, Large, theme::text);
  text(clockOf(a.hour, a.minute) == now ? "Your alarm" : "Your alarm of " + clockOf(a.hour, a.minute), C, 308, 380, Small, theme::dim);
  drawButtons("Snooze", "Stop", theme::accent);
}

// When one rings within a day.
std::string Ui::alarmLine() const {
  if (!dev_.clockValid) return "";
  const int64_t now = time(nullptr), s = alarms.next(now);
  return s < 0 || s > 86400 ? "" : clockOf(now + s);
}
