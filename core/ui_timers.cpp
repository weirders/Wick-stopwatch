// The page with the timers. A list of all of them, and one of them opened to set it, start it or give it a spoken message.
#include <math.h>
#include <stdio.h>

#include <algorithm>

#include "fonts_data.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static constexpr int kPlusY = 408, kTrashY = 96, kFieldY = 178, kNoteY = 274;
static constexpr int kDoY = 310, kDoH = 54, kDoW = 112;           // the two buttons, narrow enough to stay inside the ring
static constexpr int kRing = 199, kRingHalf = 15, kEdge = 160;   // kEdge: a finger further from the middle turns the ring
static constexpr uint32_t kFirst = 5 * 60, kLonger = 60;         // seconds: a new timer, and "+1 min"
static constexpr uint32_t kGuardMs = 800;                        // a finger that was on its way to something else
static constexpr int kStep[] = {3600, 60, 1};                    // seconds per hour, minute, second
static constexpr float kDegrees[] = {15, 6, 6};                  // on the ring for one of those

using State = Timers::State;
using Voice = VoiceBox::State;

static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

// Rounded up, so a timer of five minutes starts at 5:00 and ends when it reaches 0:00.
static std::string countdown(uint32_t ms) {
  char b[16];
  const unsigned s = (ms + 999) / 1000;
  if (s >= 3600) snprintf(b, sizeof b, "%u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
  else snprintf(b, sizeof b, "%u:%02u", s / 60, s % 60);
  return b;
}

// "5 minutes", "1 h 30 min", "1 min 20 s"
static std::string inWords(uint32_t s) {
  const uint32_t h = s / 3600, m = s / 60 % 60, r = s % 60;
  auto one = [](uint32_t n, const char* what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); };
  if (!!h + !!m + !!r <= 1) return h ? one(h, "hour") : m ? one(m, "minute") : one(r, "second");
  std::string t;
  if (h) t = std::to_string(h) + " h";
  if (m) t += (t.empty() ? "" : " ") + std::to_string(m) + " min";
  if (r) t += (t.empty() ? "" : " ") + std::to_string(r) + " s";
  return t;
}

// ---- The list --------------------------------------------------------------------------------

void Ui::timerRows(int n, int& top, int& step, int& height) const {
  step = n <= 3 ? 90 : n == 4 ? 72 : 64;
  height = step - 8;
  top = (n < Timers::kMax ? 218 : 226) - (n * step - 8) / 2;
}

void Ui::drawTimers() {
  if (timerOpen_ >= 0) return drawOneTimer();
  const uint32_t now = plat::ms();
  const auto order = timers.order(now);
  const int n = order.size();
  int top, step, height;
  timerRows(n, top, step, height);
  if (!n) {
    drawClip(c_, C, 180, 190, Clip::Timer, now % 60000);
    text("No timers yet", C, 312, 380, Medium, theme::dim);
  }
  for (int k = 0, y = top; k < n; k++, y += step) {
    const int i = order[k];
    const Timers::Timer& t = timers.at(i);
    const int edge = std::max(abs(y - C), abs(y + height - C));
    const int half = std::min(190, (int)sqrtf(222.0f * 222 - edge * edge));
    const uint32_t left = timers.left(i, now);
    const bool runs = t.state == State::Running;
    c_.fillSmoothRoundRect(C - half, y, half * 2, height, height / 2, rgb(theme::card));
    if (t.state != State::Idle) {  // the part that is left
      const int w = std::min<int64_t>(half * 2, (int64_t)half * 2 * left / std::max<uint32_t>(t.seconds * 1000, 1));
      c_.setClipRect(C - half, y, w, height);
      c_.fillSmoothRoundRect(C - half, y, half * 2, height, height / 2, rgb(theme::cardOn));
      c_.clearClipRect();
    }
    const int mid = y + height / 2;
    text(t.message ? ICON_MICROPHONE : ICON_TIMER_OUTLINE, C - half + 34, mid, 60, Icon, t.message ? theme::accent : theme::dim);
    const uint32_t color = runs ? theme::text : t.state == State::Paused ? theme::accent : theme::dim;
    const std::string s = countdown(left);
    if (n <= 3) drawDigits(s, mid, color, C - 4);
    else text(s, C - 4, mid, 200, Medium, color);
    text(runs ? ICON_PAUSE : ICON_PLAY, C + half - 36, mid, 60, Icon, runs ? theme::dim : theme::accent);
  }
  if (n < Timers::kMax) {
    c_.fillSmoothCircle(C, kPlusY, 27, rgb(theme::accent));
    text(ICON_PLUS, C, kPlusY, 60, Icon, theme::ink);
  }
  drawDots();
}

void Ui::tapTimers(int x, int y, uint32_t at) {
  if (timerOpen_ >= 0) return tapOneTimer(x, y, at);
  const uint32_t now = plat::ms();
  const auto order = timers.order(now);
  const int n = order.size();
  int top, step, height;
  timerRows(n, top, step, height);
  if (n < Timers::kMax && (hypotf(x - C, y - kPlusY) < 40 || !n)) return newTimer();
  const int k = y < top ? -1 : (y - top) / step;
  if (k < 0 || k >= n) return;
  if (x > C + 90) toggleTimer(order[k], at);
  else openTimer(order[k]);
}

void Ui::newTimer() {
  const int i = timers.add(kFirst);
  if (i < 0) return;
  openTimer(i);
  timerFresh_ = true;
}

void Ui::openTimer(int i) {
  timerOpen_ = i;
  timerFresh_ = false;
  timerField_ = 1;
  trashAt_ = 0;
  dirty_ = true;
}

// Back to the list. A new timer that was not used in any way does not stay behind.
void Ui::closeTimer() {
  if (timerOpen_ < 0) return;
  const Voice v = voice_.state();
  if (v == Voice::Waking || v == Voice::Recording) voice_.stopRecording(), timerFresh_ = false;
  if (v == Voice::Playing) voice_.hush();
  if (timerFresh_) timers.remove(timerOpen_);
  timerOpen_ = -1;
  timerFresh_ = timerTurning_ = false;
  dirty_ = true;
}

void Ui::toggleTimer(int i, uint32_t at) {
  if (timers.at(i).state == State::Running) timers.pause(i, at);
  else timers.start(i, at);
  timerFresh_ = false;
  buzz(30);
  dirty_ = true;
}

// ---- Shared with the alarms ------------------------------------------------------------------

// The ring along the edge that a finger turns. deg: how far.
void Ui::drawTurnRing(float deg, int dots) {
  auto knob = [&](float at, int r, uint32_t color) {
    const float a = (at - 90) * (float)M_PI / 180;
    c_.fillSmoothCircle(C + (int)lroundf(cosf(a) * kRing), C + (int)lroundf(sinf(a) * kRing), r, rgb(color));
  };
  c_.fillArc(C, C, kRing + kRingHalf, kRing - kRingHalf, 0, 360, rgb(theme::card));
  for (int i = 0; i < dots; i++) knob(i * 360.0f / dots, 2, theme::faint);
  if (deg >= 1) c_.fillArc(C, C, kRing + kRingHalf, kRing - kRingHalf, 270, 270 + deg, rgb(theme::accent));
  knob(0, kRingHalf, deg > 0 ? theme::accent : theme::card);
  knob(deg, 21, theme::text);
}

// What goes on with the spoken message. True while it listens.
bool Ui::drawVoiceLine(int y, bool message) {
  const Voice v = voice_.state();
  const bool hearing = v == Voice::Waking || v == Voice::Recording;
  char b[48];
  if (v == Voice::Recording) {
    snprintf(b, sizeof b, "Recording, %u s left", (unsigned)((VoiceBox::kMaxMs - std::min(voice_.length(), VoiceBox::kMaxMs) + 999) / 1000));
    const int w = 20 + voice_.level() * 200 / 100;
    c_.fillSmoothRoundRect(C - w / 2, y + 20, w, 8, 4, rgb(theme::bad));
  }
  text(v == Voice::Waking      ? "One moment"
       : v == Voice::Recording ? b
       : v == Voice::Saving    ? "Keeping your message"
       : v == Voice::Playing   ? "This is your message"
       : message             ? "Tap here to hear your message"
                               : "Hold the left button and speak",
       C, y, 300, Small, hearing ? theme::bad : message && v == Voice::Idle ? theme::accent : theme::dim);
  return hearing;
}

void Ui::drawLowButtons(const char* no, const char* yes, uint32_t tone) {
  c_.fillSmoothRoundRect(C - 6 - kDoW, kDoY, kDoW, kDoH, kDoH / 2, rgb(theme::card));
  c_.fillSmoothRoundRect(C + 6, kDoY, kDoW, kDoH, kDoH / 2, rgb(tone));
  text(no, C - 6 - kDoW / 2, kDoY + kDoH / 2, kDoW - 12, Medium, theme::text);
  text(yes, C + 6 + kDoW / 2, kDoY + kDoH / 2, kDoW - 12, Medium, theme::bg);
}

int Ui::lowButtonAt(int x, int y) const {
  return abs(y - kDoY - kDoH / 2) >= 36 || abs(x - C) >= 134 || abs(x - C) <= 5 ? 0 : x < C ? -1 : 1;
}

// ---- One timer -------------------------------------------------------------------------------

void Ui::drawOneTimer() {
  const uint32_t now = plat::ms();
  const Timers::Timer& t = timers.at(timerOpen_);
  const uint32_t left = timers.left(timerOpen_, now);
  const bool idle = t.state == State::Idle;
  if (idle) {
    const uint32_t part[] = {t.seconds / 3600, t.seconds / 60 % 60, t.seconds % 60};
    drawTurnRing(part[timerField_] * kDegrees[timerField_], 12);
    static const char* names[] = {"hours", "min", "sec"};
    for (int f = 0; f < 3; f++) {
      char b[8];
      snprintf(b, sizeof b, "%02u", (unsigned)part[f]);
      const int x = C + (f - 1) * 112;
      const bool on = f == timerField_;
      drawDigits(b, kFieldY, on ? theme::accent : part[f] ? theme::text : theme::faint, x);
      if (f) drawDigits(":", kFieldY - 4, theme::faint, x - 56);
      text(names[f], x, kFieldY + 52, 100, Small, on ? theme::accent : theme::dim);
    }
  } else {
    const float deg = std::min(360.0f, 360.0f * left / std::max<uint32_t>(t.seconds * 1000, 1));
    c_.fillArc(C, C, kRing + kRingHalf, kRing - kRingHalf, 0, 360, rgb(theme::card));
    if (deg >= 1) c_.fillArc(C, C, kRing + kRingHalf, kRing - kRingHalf, 270, 270 + deg, rgb(t.state == State::Running ? theme::accent : theme::line));
    drawDigits(countdown(left), kFieldY + 6, t.state == State::Running ? theme::text : theme::accent);
    text((t.state == State::Paused ? "paused, " : "of ") + inWords(t.seconds), C, kFieldY + 62, 260, Small, theme::dim);
  }

  const bool sure = trashAt_ && now - trashAt_ < 3000;
  text(ICON_DELETE_OUTLINE, C, kTrashY, 60, Icon, sure ? theme::bad : theme::faint);
  if (sure) text("Tap again to delete", C, kTrashY + 30, 240, Small, theme::bad);

  const bool hearing = drawVoiceLine(kNoteY, t.message);
  if (idle || hearing) drawLowButtons(hearing ? "Stop" : t.message ? "Redo" : "Record", "Start", theme::accent);
  else drawLowButtons("Reset", t.state == State::Running ? "Pause" : "Go on", t.state == State::Running ? theme::warn : theme::accent);
}

void Ui::tapOneTimer(int x, int y, uint32_t at) {
  const int i = timerOpen_, button = lowButtonAt(x, y);
  const Timers::Timer& t = timers.at(i);
  const Voice v = voice_.state();
  const bool hearing = v == Voice::Waking || v == Voice::Recording;
  if (hypotf(x - C, y - kTrashY) < 38) {
    const uint32_t now = plat::ms();
    if (!trashAt_ || now - trashAt_ > 3000) {
      trashAt_ = std::max<uint32_t>(now, 1);
      return;
    }
    if (hearing) voice_.stopRecording();
    voice_.hush();
    timers.remove(i);
    timerOpen_ = -1;
    timerFresh_ = false;
    buzz(40);
  } else if (button < 0) {
    if (hearing) voice_.stopRecording();
    else if (t.state == State::Idle) speak(i, 0);
    else timers.reset(i), buzz(20);
  } else if (button > 0) {
    if (hearing) voice_.stopRecording();
    startTimer(at);
  } else if (abs(y - kNoteY) < 24 && t.message) {
    if (v == Voice::Playing) voice_.hush();
    else if (v == Voice::Idle) voice_.play(i);
  } else if (t.state == State::Idle && y > 130 && y < kFieldY + 76) {
    timerField_ = std::clamp((x - C + 168) / 112, 0, 2);
    buzz(15);
  }
}

// Starting one shows all of them, so you see it count down next to the others.
void Ui::startTimer(uint32_t at) {
  const int i = timerOpen_;
  if (timers.at(i).state == State::Idle && !timers.at(i).seconds) {
    toast_ = "Set a time first, along the edge";
    toastUntil_ = plat::ms() + 2500;
    return;
  }
  const bool begins = timers.at(i).state != State::Running;
  toggleTimer(i, at);
  if (begins) closeTimer();
}

void Ui::speak(int place, uint32_t backMs) {
  if (voice_.state() == Voice::Playing) voice_.hush();
  timerFresh_ = alarmFresh_ = false;
  voice_.record(place, backMs);
  dirty_ = true;
}

// A finger near the edge that goes along it. One that goes to the middle is a swipe.
bool Ui::turnsTimer(int dx, int dy) const {
  if (panel_ || (page_ == Alarm ? alarmOpen_ < 0 : page_ != Countdown || timerOpen_ < 0 || timers.at(timerOpen_).state != State::Idle)) return false;
  const float x = x0_ - C, y = y0_ - C, r = hypotf(x, y);
  if (r < kEdge) return false;
  return fabsf(x * dy - y * dx) > fabsf(x * dx + y * dy);
}

void Ui::turnTimer(int x, int y) {
  const float a = atan2f(y - C, x - C) * 180 / (float)M_PI;
  float d = a - timerAngle_;
  if (d > 180) d -= 360;
  if (d < -180) d += 360;
  timerAngle_ = a;
  if (hypotf(x - C, y - C) < 60) return;  // too close to the middle to tell
  const bool alarm = page_ == Alarm;
  timerRest_ += d / (alarm ? alarmField_ ? 6 : 15 : kDegrees[timerField_]);
  const int steps = (int)(timerRest_ + copysignf(0.25f, timerRest_));  // a little early, but not to and fro when the finger trembles
  if (!steps) return;
  timerRest_ -= steps;
  if (alarm) {
    const Alarms::Alarm& a = alarms.at(alarmOpen_);
    const int h = alarmField_ ? a.hour : ((a.hour + steps) % 24 + 24) % 24, m = alarmField_ ? ((a.minute + steps) % 60 + 60) % 60 : a.minute;
    return setAlarm(h * 60 + m, a.days);
  }
  const int64_t s = (int64_t)timers.at(timerOpen_).seconds + (int64_t)steps * kStep[timerField_];
  const int64_t most = Timers::kLongest;
  if (s < 0 || s > most) timerRest_ = 0;
  timers.set(timerOpen_, std::clamp<int64_t>(s, 0, most));
  timerFresh_ = false;
  dirty_ = true;
}

// ---- When one runs out -----------------------------------------------------------------------

bool Ui::ringing() const { return !presenting_ && m_.talk != Talk::Listening && rings() >= 0; }

int Ui::rings() const {
  const int alarm = alarms.ringing();
  return alarm >= 0 ? Timers::kMax + alarm : timers.ringing();
}

void Ui::watchTimers() {
  const uint32_t now = plat::ms();
  if (timers.tick(now)) dirty_ = true;
  if (dev_.clockValid && alarms.tick(time(nullptr), !ringing())) dirty_ = true;
  if (const int place = voice_.saved(); place >= 0) {
    if (place < Timers::kMax) timers.setMessage(place, true);
    else alarms.setMessage(place - Timers::kMax, true);
    if (place == timerOpen_ || (alarmOpen_ >= 0 && place == Timers::kMax + alarmOpen_)) voice_.play(place);
    dirty_ = true;
  }
  if (voice_.failed()) {
    toast_ = "I heard nothing";
    toastUntil_ = now + 2500;
    dirty_ = true;
  }
  const int which = ringing() ? rings() : -1;
  if (which != ringShown_) {
    if (which >= 0) {
      if (voice_.state() == Voice::Playing) voice_.hush();
      timerTurning_ = pulling_ = false;
      panel_ = false;
      wake();
      shotMs_ = 0;
      ringSince_ = now;
      if (which < Timers::kMax) tellApp("timer", "Time is up", inWords(timers.at(which).seconds));
      else tellApp("alarm", "Alarm", "");
      ringBuzzAt_ = now;
    }
    if (ringShown_ >= 0) voice_.hush();
    ringShown_ = which;
    dirty_ = true;
  }
  if (which < 0) return;
  if (voice_.state() == Voice::Playing) voice_.hush();
  if (voice_.state() == Voice::Waking || voice_.state() == Voice::Recording) voice_.stopRecording();
  if (voice_.state() == Voice::Idle) voice_.ring(which, which < Timers::kMax ? timers.at(which).message : alarms.at(which - Timers::kMax).message);
  if ((int32_t)(now - ringBuzzAt_) >= 0) ringBuzzAt_ = now + 1600, buzz(500);
}

void Ui::drawRinging() {
  const uint32_t now = plat::ms();
  const int i = rings();
  if (i >= Timers::kMax) return drawAlarmRings(i - Timers::kMax);
  const Timers::Timer& t = timers.at(i);
  drawClip(c_, C, 150, 210, Clip::TimerDone, now - ringSince_);
  text("Time is up", C, 272, 400, Medium, theme::accent);
  const uint32_t late = (now - t.endAt) / 1000;
  text(inWords(t.seconds) + (late < 60 ? "" : ", " + inWords(late / 60 * 60) + " ago"), C, 306, 380, Small, theme::dim);
  drawButtons("+1 min", "Stop", theme::accent);
}

void Ui::stopRinging(bool longer) {
  const int i = rings();
  if (i < 0) return;
  if (i >= Timers::kMax) longer ? alarms.snooze(i - Timers::kMax, time(nullptr)) : alarms.stop(i - Timers::kMax);
  else if (longer) timers.again(i, kLonger, plat::ms());
  else timers.reset(i);
  buzz(30);
  dirty_ = true;
}

void Ui::hushRinging() { stopRinging(alarms.ringing() >= 0); }

void Ui::tapRinging(int x, int y) {
  const int button = buttonAt(x, y);
  if (button && plat::ms() - ringSince_ > kGuardMs) stopRinging(button < 0);
}

std::string Ui::timerLine() const {
  const uint32_t now = plat::ms();
  std::string s;
  int n = 0;
  for (int i : timers.order(now)) {
    if (timers.at(i).state != State::Running || n == 3) break;
    s += (n++ ? ",  " : "") + countdown(timers.left(i, now));
  }
  return n ? (n == 1 ? "Timer " : "Timers ") + s : "";
}
