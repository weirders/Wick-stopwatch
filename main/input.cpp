#include "input.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <mutex>

#include "knife.h"
#include "level.h"
#include "platform.h"
#include "red_button.h"
#include "shake.h"
#include "touch_filter.h"

static constexpr int kLookMs = 10, kCalmMs = 30;
static constexpr uint32_t kRedMs = 50;
static constexpr int kQueue = 96, kRoom = 16;  // the last places are kept for what must not get lost
static constexpr uint32_t kLog = 4000;         // about half a minute of touching

struct Line {
  uint32_t ms;
  int16_t a, b;
  char what[12];
};

static QueueHandle_t queue;
static std::atomic<bool> calmNow{false}, secretNow{false};
static std::mutex logMutex;
static Line* lines = nullptr;
static uint32_t lineCount = 0;

void input::secret(bool on) { secretNow = on; }

void input::note(const char* what, int a, int b) {
  std::lock_guard<std::mutex> l(logMutex);
  if (!lines) return;
  Line& n = lines[lineCount++ % kLog];
  n.ms = plat::ms(), n.a = a, n.b = b;
  strlcpy(n.what, what, sizeof n.what);
}

void input::sendLog(const std::function<bool(const char*)>& out) {
  uint32_t to, at;
  {
    std::lock_guard<std::mutex> l(logMutex);
    to = lines ? lineCount : 0;
    at = to > kLog ? to - kLog : 0;
  }
  for (; at < to; at++) {
    Line n;
    {
      std::lock_guard<std::mutex> l(logMutex);
      if (lineCount - at > kLog) continue;  // overwritten in the meantime
      n = lines[at % kLog];
    }
    char s[64];
    snprintf(s, sizeof s, "%lu %s %d %d", (unsigned long)n.ms, n.what, n.a, n.b);
    if (!out(s)) return;
  }
}

static void put(const input::Event& e) {
  bool move = e.kind == input::Event::Touch && e.on;
  if (move && uxQueueSpacesAvailable(queue) < kRoom) return;
  xQueueSend(queue, &e, 0);
}

// The gyroscope has a new value 200 times per second, so each look finds one. Two looks can find the same movement only when
// the chip did not answer, and then the next step counts for both.
static void feel(const input::Sensors& to) {
  static uint32_t last = 0;
  const bool knife = to.knife.active(), level = to.level.active();
  if (!knife && !level) {
    last = 0;
    return;
  }
  if (!(M5.Imu.update() & m5::IMU_Class::sensor_mask_gyro)) return;
  const auto d = M5.Imu.getImuData();
  const float dt = last ? (d.usec - last) * 1e-6f : 0;
  last = d.usec;
  if (!dt) return;
  if (knife) to.knife.feed({d.accel.x, d.accel.y, d.accel.z}, {d.gyro.x, d.gyro.y, d.gyro.z}, dt);
  // The sensor lies a quarter turn and mirrored behind the screen. M5Stack's own software swaps these two as well.
  if (level) to.level.feed({d.accel.y, d.accel.x, d.accel.z}, d.gyro.z, dt);
}

// Shaking is much faster than the looks at the glass, so for that the sensor keeps its values itself until they are fetched.
// The numbers come from the data sheet of the BMI270.
static void feelShaking(Shake& shake) {
  enum : uint8_t { kId = 0x00, kLength = 0x24, kData = 0x26, kAccConf = 0x40, kFifo0 = 0x48, kFifo1 = 0x49, kCommand = 0x7E, kFlush = 0xB0 };
  static constexpr uint8_t kFast = 0xAC, kOnlyMotion = 0x40;  // 1600 per second, not averaged. No turning in the store, and no headers
  static constexpr float kStep = 8.0f / 32768;
  static uint8_t address = 0, before[3];
  auto read = [](uint8_t reg, uint8_t* to, size_t n) { return M5.In_I2C.readRegister(address, reg, to, n, 400000); };
  auto write = [](uint8_t reg, uint8_t v) { return M5.In_I2C.writeRegister8(address, reg, v, 400000); };
  if (!shake.active()) {
    if (address) {
      write(kFifo1, before[2]);
      write(kFifo0, before[1]);
      write(kAccConf, before[0]);
      write(kCommand, kFlush);
      address = 0;
    }
    return;
  }
  if (!address) {
    if (M5.Imu.getType() != m5::imu_bmi270) return;
    for (uint8_t a : {0x68, 0x69})
      if (M5.In_I2C.readRegister8(a, kId, 400000) == 0x24) address = a;
    if (!address || !read(kAccConf, before, 1) || !read(kFifo0, before + 1, 2)) return void(address = 0);
    write(kAccConf, kFast);
    write(kFifo0, 0);
    write(kFifo1, kOnlyMotion);
    write(kCommand, kFlush);
    return;
  }
  static constexpr int kMost = 40;
  uint8_t have[2];
  if (!read(kLength, have, 2)) return;
  const int n = std::min(((have[1] & 0x3F) << 8 | have[0]) / 6, kMost);
  int16_t values[3 * kMost];
  if (n && read(kData, (uint8_t*)values, n * 6)) shake.feed(values, n, kStep, (uint32_t)esp_timer_get_time());
}

static void look(const input::Sensors& to) {
  using input::Event;
  TouchFilter filter;
  bool was = false;
  uint32_t last = plat::ms(), redAt = 0;
  for (;;) {
    M5.update();
    uint32_t now = plat::ms();
    auto t = M5.Touch.getDetail();
    bool seen = t.isPressed();
    if (seen || was) {
      if (!secretNow) input::note(seen ? "at" : "gone", t.x, t.y);
      if (now - last > 3 * kLookMs && !calmNow) input::note("late", now - last);
    }
    was = seen;
    last = now;
    filter.feed(now, seen, t.x, t.y, [](bool on, int x, int y, uint32_t ms) { put({Event::Touch, on, (int16_t)x, (int16_t)y, ms}); });
    for (bool left : {true, false}) {
      auto& b = left ? M5.BtnA : M5.BtnB;
      auto send = [&](Event::Kind k, const char* name) {
        put({k, left, 0, 0, now});
        input::note(name, left ? 1 : 2);
      };
      if (b.wasPressed()) send(Event::Press, "press");
      if (b.wasHold()) send(Event::Hold, "hold");
      if (b.wasClicked()) send(Event::Click, "click");
      if (b.wasReleased()) send(Event::Release, "release");
    }
    if (now - redAt >= kRedMs) {
      redAt = now;
      if (red::pressed()) {
        put({Event::Red, false, 0, 0, now});
        input::note("red");
      }
    }
    feel(to);
    feelShaking(to.shake);
    vTaskDelay(pdMS_TO_TICKS(calmNow ? kCalmMs : kLookMs));
  }
}

void input::start(const Sensors& to) {
  M5.Imu.clearOffsetData();  // made from the first moment after switching on. The knife measures its own
  lines = (Line*)heap_caps_malloc(kLog * sizeof(Line), MALLOC_CAP_SPIRAM);
  queue = xQueueCreate(kQueue, sizeof(Event));
  M5.Touch.setFlickThresh(0);  // otherwise the library holds back the first 8 dots of every movement
  static Sensors s = to;
  xTaskCreate([](void*) { look(s); }, "input", 4096, nullptr, 9, nullptr);
}

bool input::next(Event& e) { return xQueueReceive(queue, &e, 0) == pdTRUE; }
void input::calm(bool on) { calmNow = on; }
