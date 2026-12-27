#include "movement.h"

#include <math.h>

#include <algorithm>

static constexpr double kStart = 200, kStep = 100;        // metres
static constexpr uint32_t kRestMs = 15 * 60 * 1000;       // this long in one place: the trip is over

double metresBetween(double lat1, double lon1, double lat2, double lon2) {
  constexpr double rad = M_PI / 180, metres = 6371000;
  const double x = (lon2 - lon1) * rad * cos((lat1 + lat2) / 2 * rad), y = (lat2 - lat1) * rad;
  return metres * sqrt(x * x + y * y);
}

bool Movement::seen(const std::string& id, double lat, double lon, float accuracy, uint32_t now) {
  auto [it, isNew] = people_.try_emplace(id, Person{lat, lon});
  Person& p = it->second;
  if (isNew) return false;
  const double far = metresBetween(p.lat, p.lon, lat, lon), unsure = 2.0 * std::max(0.0f, accuracy);
  if (p.onTheWay && now - p.steppedAt >= kRestMs) p.onTheWay = false;  // since then they stayed at p.lat, p.lon
  if (far < std::max(p.onTheWay ? kStep : kStart, unsure)) return false;
  const bool starts = !p.onTheWay;
  p.lat = lat, p.lon = lon;
  p.steppedAt = now;
  p.onTheWay = true;
  return starts;
}
