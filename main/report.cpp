#include "report.h"

#include <esp_attr.h>
#include <esp_core_dump.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <stdio.h>

#include <memory>

#include "model.h"
#include "platform.h"

// Survives a restart, but not a loss of power.
struct Notes {
  uint32_t magic, uptimeMs, freeInternal, lowestInternal, largestInternal;
  int net, wifiReason;
};
static constexpr uint32_t kMagic = 0x57A7C403;
RTC_NOINIT_ATTR static Notes s_notes;

static const char* reasonText(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_PANIC: return "Crash";
    case ESP_RST_INT_WDT: return "Stuck (interrupt watchdog)";
    case ESP_RST_TASK_WDT: return "Stuck (task watchdog)";
    case ESP_RST_WDT: return "Stuck (watchdog)";
    case ESP_RST_BROWNOUT: return "Power dip (brownout)";
    case ESP_RST_CPU_LOCKUP: return "Crash (processor lockup)";
    case ESP_RST_PWR_GLITCH: return "Power dip (glitch)";
    default: return nullptr;  // switched on, woke up, new settings
  }
}

std::string restartReport() {
  const char* reason = reasonText(esp_reset_reason());
  plat::log("start: reset reason %d", (int)esp_reset_reason());
  std::string s;
  if (reason) {
    s = reason;
    char b[128];
    esp_reset_reason_t r = esp_reset_reason();
    if (r != ESP_RST_BROWNOUT && r != ESP_RST_PWR_GLITCH && esp_core_dump_image_check() == ESP_OK) {
      char why[128] = "";
      if (esp_core_dump_get_panic_reason(why, sizeof why) == ESP_OK && why[0]) s += "\n" + std::string(why);
      auto d = std::make_unique<esp_core_dump_summary_t>();
      if (esp_core_dump_get_summary(d.get()) == ESP_OK) {
        snprintf(b, sizeof b, "\n%s at %08x", d->exc_task, (unsigned)d->exc_pc);
        s += b;
        for (unsigned i = 0; i < d->exc_bt_info.depth && i < 9; i++) {
          snprintf(b, sizeof b, "%s%08x", i % 3 ? " " : "\n", (unsigned)d->exc_bt_info.bt[i]);
          s += b;
        }
      }
    }
    if (s_notes.magic == kMagic) {
      snprintf(b, sizeof b, "\n%us, step %d, Wi-Fi %d, mem %u/%u/%u K", (unsigned)(s_notes.uptimeMs / 1000), s_notes.net, s_notes.wifiReason,
               (unsigned)(s_notes.freeInternal / 1024), (unsigned)(s_notes.lowestInternal / 1024), (unsigned)(s_notes.largestInternal / 1024));
      s += b;
    }
    plat::log("restart report:\n%s", s.c_str());
  }
  s_notes = {};
  return s;
}

void keepNotes(const Model& m) {
  static uint32_t last = 0;
  uint32_t now = plat::ms();
  if (now - last < 250) return;
  last = now;
  s_notes = {kMagic, now, (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (int)m.net, m.wifiReason};
  static uint32_t logged = 0;
  if (now - logged > 5000) {
    logged = now;
    plat::log("memory: internal %u free, %u lowest, %u largest; step %d", (unsigned)s_notes.freeInternal, (unsigned)s_notes.lowestInternal,
              (unsigned)s_notes.largestInternal, s_notes.net);
  }
}
