#include "recorder.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <string.h>

#include <algorithm>
#include <atomic>

#include "platform.h"

static constexpr uint32_t kRate = 16000, kRing = 65536;  // four seconds. A power of two, so the counters may wrap
static constexpr size_t kBlock = 512;
static int16_t blocks[2][kBlock];
static int16_t* ring = nullptr;
static std::atomic<uint32_t> written{0};
static std::atomic<uint32_t> heardAt{0};  // when the first real sound came, 0: not yet
static uint32_t readAt = 0, onAt = 0, lostCount = 0, seen = 0, seenAt = 0;
static bool running = false;

// Runs in the task of the microphone. It asks for the next block at once, so there is never a gap between two blocks,
// also when drawing the screen takes long.
static void onBlock(void*, void* data, size_t n) {
  const int16_t* s = (const int16_t*)data;
  uint32_t w = written.load(std::memory_order_relaxed);
  memcpy(ring + (w & (kRing - 1)), s, n * 2);  // kRing is a multiple of kBlock
  written.store(w + n, std::memory_order_release);
  if (!heardAt.load(std::memory_order_relaxed) && std::any_of(s, s + n, [](int16_t v) { return v > 1 || v < -1; }))
    heardAt = std::max<uint32_t>(plat::ms(), 1);
  M5.Mic.record((int16_t*)data, kBlock);
}

static bool request() { return M5.Mic.record(blocks[0], kBlock, kRate) && M5.Mic.record(blocks[1], kBlock, kRate); }

void recorder::on() {
  if (running) return;
  if (!ring) ring = (int16_t*)heap_caps_malloc(kRing * 2, MALLOC_CAP_SPIRAM);
  if (!ring) return;
  auto c = M5.Mic.config();
  // The chip already amplifies by 27 dB, about what M5Stack's own firmware uses. The library adds 18 dB to that,
  // which cuts off the peaks of a voice close by. 2 means: no extra. Quiet speech is made louder afterwards.
  c.magnification = 2;
  c.dma_buf_count = 16;
  c.task_priority = 10;  // above drawing and the connections
  M5.Mic.config(c);
  M5.Mic.setBufferReleaseCallback(nullptr, onBlock);
  written = heardAt = 0;
  onAt = seenAt = plat::ms();
  seen = readAt = 0;
  running = M5.Mic.begin() && request();
  if (!running) {
    plat::log("microphone: does not start");
    M5.Mic.end();
  }
}

void recorder::off() {
  if (!running) return;
  running = false;
  M5.Mic.end();
}

bool recorder::ready() {
  if (!running) return false;
  uint32_t now = plat::ms(), first = heardAt;
  return (first && now - first > 150) || now - onAt > 1800;
}

void recorder::start(uint32_t backMs) {
  uint32_t w = written.load(std::memory_order_acquire), back = std::min({backMs * (kRate / 1000), w, kRing / 2});
  readAt = w - back;
  lostCount = 0;
}

size_t recorder::read(int16_t* to, size_t max) {
  uint32_t w = written.load(std::memory_order_acquire), have = w - readAt;
  if (have > kRing - 2 * kBlock) {
    uint32_t skip = have - kRing / 2;
    lostCount += skip;
    readAt += skip;
    have -= skip;
  }
  size_t at = readAt & (kRing - 1), n = std::min<size_t>({max, have, kRing - at});
  memcpy(to, ring + at, n * 2);
  readAt += n;
  return n;
}

void recorder::keepGoing() {
  if (!running) return;
  uint32_t now = plat::ms(), w = written;
  if (w != seen) {
    seen = w;
    seenAt = now;
  } else if (now - seenAt > 1000) {  // should not happen
    plat::log("microphone: stopped by itself, starting it again");
    off();
    on();
  }
}

uint32_t recorder::lost() { return lostCount; }
