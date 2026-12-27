// The calendar as the watch shows it. Where it comes from does not matter here: at the moment Home Assistant gives it.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Appointment {
  int64_t start = 0, end = 0;  // seconds since 1970. An appointment for whole days starts and ends at midnight here
  bool allDay = false;
  std::string title, place, calendar;
  int color = 0;               // number of the calendar
};

// "2026-12-24T19:00:00+01:00", or "2026-12-24" for the start of that day here. 0 when it is something else.
int64_t parseTime(const char* s, bool* wholeDay = nullptr);
int64_t dayStart(int64_t t);   // midnight here, before t
int64_t nextDay(int64_t day);  // the midnight after that. A day can have 23 or 25 hours
void sortAppointments(std::vector<Appointment>& a);
