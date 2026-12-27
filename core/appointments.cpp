#include "appointments.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <algorithm>
#include <tuple>

static int64_t local(int y, int m, int d) {
  tm t = {};
  t.tm_year = y - 1900, t.tm_mon = m - 1, t.tm_mday = d, t.tm_isdst = -1;
  return mktime(&t);
}

static int64_t utcDays(int y, int m, int d) {  // days since 1970, from the well known civil calendar formula
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
  const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097LL + doe - 719468;
}

int64_t parseTime(const char* s, bool* wholeDay) {
  int y, mo, d, h, mi, sec = 0, n = 0;
  if (wholeDay) *wholeDay = false;
  if (!s || sscanf(s, "%4d-%2d-%2d%n", &y, &mo, &d, &n) != 3) return 0;
  s += n;
  if (!*s) {
    if (wholeDay) *wholeDay = true;
    return local(y, mo, d);
  }
  if ((*s != 'T' && *s != ' ') || sscanf(s + 1, "%2d:%2d:%2d%n", &h, &mi, &sec, &n) != 3) return 0;
  s += 1 + n;
  if (*s == '.') s += 1 + strspn(s + 1, "0123456789");
  int oh = 0, om = 0;
  if (*s == '+' || *s == '-') {
    if (sscanf(s + 1, "%2d:%2d", &oh, &om) != 2) return 0;
    if (*s == '-') oh = -oh, om = -om;
  } else if (*s != 'Z') {
    return local(y, mo, d) + h * 3600 + mi * 60 + sec;
  }
  return utcDays(y, mo, d) * 86400 + (h - oh) * 3600 + (mi - om) * 60 + sec;
}

int64_t dayStart(int64_t t) {
  time_t v = t;
  tm l;
  localtime_r(&v, &l);
  return local(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday);
}

int64_t nextDay(int64_t day) { return dayStart(day + 36 * 3600); }

void sortAppointments(std::vector<Appointment>& a) {
  std::stable_sort(a.begin(), a.end(), [](const Appointment& x, const Appointment& y) {
    return std::tuple(x.start, !x.allDay, x.end) < std::tuple(y.start, !y.allDay, y.end);
  });
}
