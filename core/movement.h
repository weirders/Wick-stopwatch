// Finds out when somebody sets off, from the positions that Home Assistant gets from their phone. Phones report now and then
// and are sometimes far off, so a small jump is not a trip. One trip gives one message, also with a stop on the way.
#pragma once
#include <cstdint>
#include <map>
#include <string>

class Movement {
 public:
  // True when this position means that a trip starts. accuracy: in metres, 0 when unknown.
  bool seen(const std::string& id, double lat, double lon, float accuracy, uint32_t now);

 private:
  struct Person {
    double lat, lon;        // resting: the place where they stay. On the way: the last clear step
    uint32_t steppedAt = 0;
    bool onTheWay = false;
  };
  std::map<std::string, Person> people_;
};

double metresBetween(double lat1, double lon1, double lat2, double lon2);
