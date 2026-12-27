#include "weather.h"

#include <string.h>

RainOutlook rainOutlook(const std::vector<WeatherHour>& hours, int64_t now) {
  RainOutlook r;
  for (auto& h : hours) {
    if (h.at + 3600 <= now) continue;
    if (h.wet && !r.from) r.from = h.at, r.snow = h.snow;
    if (!h.wet && r.from) return r.until = h.at, r;
  }
  return r;
}

bool isWet(const char* condition, float mm, float chance, bool& snow) {
  snow = strstr(condition, "snow") != nullptr;
  if (chance >= 0 && chance < 40) return false;
  if (mm >= 0) return mm >= 0.2f;  // less than that does not make anybody wet
  return snow || strstr(condition, "rain") || !strcmp(condition, "pouring") || !strcmp(condition, "hail");
}
