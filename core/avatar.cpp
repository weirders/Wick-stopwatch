#include "avatar.h"

#include "platform.h"

namespace {
// Each step is cheaper than the one before.
struct Step { int fps, smooth; };
constexpr Step steps[] = {{kWickFps, kWickSmooth}, {kWickFps, 2}, {12, 2}, {12, 1}, {8, 1}, {4, 1}};
constexpr int kSteps = sizeof steps / sizeof steps[0];
int step = 0, slowInARow = 0;

int fpsNow() { return steps[step].fps < kWickFps ? steps[step].fps : kWickFps; }
int smoothNow() { return steps[step].smooth < kWickSmooth ? steps[step].smooth : kWickSmooth; }

// Drawing Wick may take at most 40% of the time between two pictures. The rest is for text and the display.
void judge(uint32_t took) {
  if (!kWickAuto) return;
  slowInARow = took * 5 > wickFrameMs() * 2 ? slowInARow + 1 : 0;
  if (slowInARow < 8 || step + 1 >= kSteps) return;
  slowInARow = 0;
  step++;
  plat::log("wick: %u ms per picture is slow, now %d fps, smoothing %d", (unsigned)took, fpsNow(), smoothNow());
}

WickHat wickHat(Hat h) {
  return h == Hat::Hermes ? WickHat::Hermes : h == Hat::Night ? WickHat::Night : h == Hat::Christmas ? WickHat::Christmas : WickHat::None;
}

Clip clipFor(Mood mood, Hat hat) {
  switch (mood) {
    case Mood::Listening: return Clip::Listening;
    case Mood::Thinking: return hat == Hat::Hermes ? Clip::HermesThinking : Clip::Thinking;
    case Mood::Answering: return Clip::Answering;
    case Mood::Done: return Clip::Done;
    case Mood::Event: return Clip::Ask;
    case Mood::Error: return Clip::Error;
    case Mood::Offline: return Clip::Offline;
    case Mood::Asleep: return Clip::Asleep;
    default: return Clip::Idle;
  }
}
}  // namespace

uint32_t wickFrameMs() { return 1000 / fpsNow(); }

void drawClip(M5Canvas& c, int cx, int cy, int size, Clip clip, uint32_t ms, int level, Hat hat, int32_t flat) {
  uint32_t start = plat::ms();
  WickTarget t{static_cast<uint16_t*>(c.getBuffer()), (int)c.width(), (int)c.height(), true};
  wickDraw(t, cx, cy, size, clip, ms, level, wickHat(hat), smoothNow(), flat);
  judge(plat::ms() - start);
}

void drawAvatar(M5Canvas& c, int cx, int cy, int size, Mood mood, uint32_t now, Hat hat, int level) {
  static Clip clip = Clip::Count;
  static Mood lastMood = Mood::Idle;
  static uint32_t started = 0;
  static int turn = 0;
  static const Clip pastime[] = {Clip::Look, Clip::Whistle, Clip::Look, Clip::Juggle, Clip::Look, Clip::Dance};
  if (clip == Clip::Count || mood != lastMood || (mood != Mood::Idle && clip != clipFor(mood, hat))) {
    clip = clipFor(mood, hat);
    lastMood = mood;
    started = now;
  } else if (mood == Mood::Idle) {  // four quiet rounds, then a pastime
    uint32_t rounds = clip == Clip::Idle ? 4 : 1;
    if (now - started >= clipDuration(clip) * rounds) {
      clip = clip == Clip::Idle && hat != Hat::Night ? pastime[turn++ % 6] : Clip::Idle;
      started = now;
    }
  }
  drawClip(c, cx, cy, size, clip, now - started, level, hat);
}
