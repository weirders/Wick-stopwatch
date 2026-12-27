// Wick, the candle who lives in the watch. Drop-in replacement for core/avatar.h.
// Drawing: wick_player.cpp. Data: wick_anim.cpp, made by wick-anim/build.js.
#pragma once
#include <cstdint>

#include "gfx.h"
#include "wick_player.h"

// ---- Turn the smoothness down here ----
constexpr int kWickFps = 20;     // most pictures per second
constexpr int kWickSmooth = 4;   // edge quality: 4, 2 or 1
constexpr bool kWickAuto = true; // step both down by itself when drawing takes too long

enum class Mood { Idle, Listening, Thinking, Answering, Done, Event, Error, Offline, Asleep };
enum class Hat { None, Night, Hermes, Christmas };

// One clip. ms: time since it started. level: 0..100, microphone level (Listening) or battery percentage (Charging).
void drawClip(M5Canvas& c, int cx, int cy, int size, Clip clip, uint32_t ms, int level = 0, Hat hat = Hat::None,
              int32_t flat = -1);  // flat: 0xRRGGBB draws only the silhouette, in that colour
inline uint32_t clipDuration(Clip clip) { return wickInfo(clip).ms; }
inline bool clipLoops(Clip clip) { return wickInfo(clip).loop; }

// The clip that fits a mood. now: any running millisecond clock; a new mood starts its clip at the beginning.
// When idle, Wick now and then looks around, whistles, juggles or dances.
void drawAvatar(M5Canvas& c, int cx, int cy, int size, Mood mood, uint32_t now, Hat hat = Hat::None, int level = 0);

// How long to wait between two pictures, in ms. Grows by itself when drawing is slow.
uint32_t wickFrameMs();
