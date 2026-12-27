#include "red_button.h"

#include <M5Unified.h>

#include <atomic>

#include "platform.h"

// From the M5PM1 manual.
static constexpr uint8_t kChip = 0x6E;
static constexpr uint8_t kPower = 0x06, kLight = 1 << 4;
static constexpr uint8_t kStatus = 0x48, kDown = 1 << 0, kWasDown = 1 << 7;  // reading it clears kWasDown
static constexpr uint8_t kButton = 0x49, kNoRestart = 1 << 0;
static constexpr uint32_t kHz = 100000;

static std::atomic<int> failed{0};

static bool setRestart(bool on) {
  for (int i = 0; i < 5; i++) {
    uint8_t v;
    if (M5.In_I2C.readRegister(kChip, kButton, &v, 1, kHz)) {
      if (!(v & kNoRestart) == on) return true;
      M5.In_I2C.writeRegister8(kChip, kButton, on ? v & ~kNoRestart : v | kNoRestart, kHz);
    }
    plat::sleepMs(5);
  }
  plat::log("red button: the power chip did not take the setting");
  return false;
}

void red::begin() { setRestart(false); }
bool red::armToWake() { return setRestart(true); }

bool red::pressed() {
  static bool was = true;  // the press that switched the watch on does not count
  uint8_t v;
  if (!M5.In_I2C.readRegister(kChip, kStatus, &v, 1, kHz)) {
    if (failed < 1000) failed++;
    return false;
  }
  failed = 0;
  const bool now = v & (kDown | kWasDown), press = now && !was;
  was = now;
  return press;
}

bool red::answers() { return failed < 50; }

void red::light(bool on) {
  if (on) M5.In_I2C.bitOn(kChip, kPower, kLight, kHz);
  else M5.In_I2C.bitOff(kChip, kPower, kLight, kHz);
}
