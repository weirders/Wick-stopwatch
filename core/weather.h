// Rain in the coming hours, out of the hourly forecast that Home Assistant has.
#pragma once
#include <cstdint>
#include <vector>

struct WeatherHour {
  int64_t at = 0;  // the start of the hour, seconds since 1970
  bool wet = false, snow = false;
};
struct RainOutlook {
  int64_t from = 0, until = 0;  // until 0: it goes on after the last hour that is known. from 0: it stays dry
  bool snow = false;
  bool now(int64_t t) const { return from && from <= t; }
};
RainOutlook rainOutlook(const std::vector<WeatherHour>& hours, int64_t now);  // the first rain from now on
bool isWet(const char* condition, float mm, float chance, bool& snow);        // mm and chance (per cent) below 0: not known
