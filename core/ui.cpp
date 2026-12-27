#include "ui.h"

#include <limits.h>
#include <math.h>
#include <time.h>

#include <algorithm>

#include "avatar.h"
#include "fonts_data.h"
#include "pet_room.h"
#include "platform.h"
#include "screen_power.h"
#include "theme.h"

static constexpr int C = kScreen / 2;
static constexpr int kRowH = 78, kRowStep = 88, kListTop = 98;
// On this glass 10 dots are about a millimetre. A finger that rolls a little while it taps is not a swipe.
static constexpr int kDragStart = 20, kSwipe = 40;
static constexpr int kTapSlack = 30;                                 // a very short touch may move this far and is still a tap
static constexpr uint32_t kTapMs = 220, kQuickMs = 350;
static constexpr uint32_t kBothMs = 3000;                             // both buttons, for the map
static constexpr int kPullTop = 84, kPullTopMap = 48;                // a swipe down that starts above this opens the settings
// The rows in the settings panel. The first is the slider for the brightness.
static constexpr int kSetTop = 66, kSetH = 50, kSetStep = 56, kSetRows = 6, kSliders = 2;  // the first two rows are sliders
static constexpr int kMenuFrom = 424, kMenuPull = 50, kDotsFrom = 438;  // up from the bottom edge, or a tap on the dots: the menu
static constexpr uint32_t kSlipMs = 1000;
static constexpr int kSetWifi = 2, kSetMoves = kSetRows;  // these two stand next to each other
static constexpr int kSlideFrom = C - 112, kSlideTo = C + 148;
static constexpr int kButtonY = 340, kButtonH = 60, kButtonW = 128;
static constexpr int kStepX = 160, kStepY = 222;                     // less and more, for the angle of a knife
static constexpr uint32_t kHoldMs = 550, kConfirmMs = 4000;

static constexpr float kGood = 1.5f, kNear = 3, kOnStone = 12, kSloped = 6;            // degrees from the wanted angle of a knife

static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

// Half the width of the round screen at height y, with a margin.
static int halfWidth(int y, int margin = 14) {
  int d = y - C, r = C - margin;
  return abs(d) >= r ? 0 : (int)sqrtf((float)(r * r - d * d));
}

static bool isBarrier(const Entity& e) {  // things that open the house
  return e.domain() == "lock" || (e.domain() == "cover" && (e.deviceClass == "garage" || e.deviceClass == "gate" ||
                                                            e.deviceClass == "door"));
}

static const char* iconFor(const Entity& e) {
  std::string d = e.domain();
  if (d == "light") return ICON_LIGHTBULB;
  if (d == "switch") return e.deviceClass == "outlet" ? ICON_POWER_PLUG : ICON_TOGGLE_SWITCH;
  if (d == "input_boolean") return ICON_TOGGLE_SWITCH;
  if (d == "fan") return ICON_FAN;
  if (d == "cover") return isBarrier(e) ? ICON_GARAGE : ICON_WINDOW_SHUTTER;
  if (d == "lock") return e.state == "unlocked" ? ICON_LOCK_OPEN_VARIANT : ICON_LOCK;
  if (d == "scene") return ICON_PALETTE;
  if (d == "script" || d == "automation") return ICON_SCRIPT_TEXT;
  if (d == "button" || d == "input_button") return ICON_GESTURE_TAP_BUTTON;
  if (d == "climate") return ICON_THERMOSTAT;
  if (d == "media_player") return ICON_PLAY_PAUSE;
  if (e.deviceClass == "temperature") return ICON_THERMOMETER;
  if (e.deviceClass == "humidity") return ICON_WATER_PERCENT;
  if (e.deviceClass == "power" || e.deviceClass == "energy") return ICON_FLASH;
  if (e.deviceClass == "motion" || e.deviceClass == "occupancy") return ICON_MOTION_SENSOR;
  if (e.deviceClass == "door" || e.deviceClass == "window" || e.deviceClass == "opening") return ICON_DOOR;
  return ICON_EYE;
}

static std::string titleCase(std::string s) {
  std::replace(s.begin(), s.end(), '_', ' ');
  if (!s.empty()) s[0] = toupper(s[0]);
  return s;
}

static std::string number(float v, int decimals = 0) {
  char b[24];
  snprintf(b, sizeof b, "%.*f", decimals, v);
  return b;
}

static std::string stateText(const Entity& e) {
  if (e.state.empty()) return "Loading";
  if (!e.available()) return titleCase(e.state);
  std::string d = e.domain();
  if (d == "light" && e.state == "on" && e.brightness >= 0) return number(roundf(e.brightness / 2.55f)) + "%";
  if (d == "climate") {
    std::string s = titleCase(e.state);
    if (!isnan(e.current)) s += "  " + number(e.current, 1) + "°";
    if (!isnan(e.target)) s += " → " + number(e.target, 1) + "°";
    return s;
  }
  if (d == "cover" && e.state == "open" && !isnan(e.position) && e.position < 100) return "Open " + number(e.position) + "%";
  if (d == "scene" || d == "button" || d == "input_button" || d == "script") return "Tap to run";
  if (d == "binary_sensor") {
    if (e.deviceClass == "door" || e.deviceClass == "window" || e.deviceClass == "opening" || e.deviceClass == "garage_door")
      return e.state == "on" ? "Open" : "Closed";
    if (e.deviceClass == "motion" || e.deviceClass == "occupancy") return e.state == "on" ? "Detected" : "Clear";
  }
  if (!e.unit.empty()) return e.state + (e.unit[0] == '%' || (uint8_t)e.unit[0] == 0xC2 ? "" : " ") + e.unit;
  return titleCase(e.state);
}

// 1:02:03, or 2:03.45 with hundredths. An hour and more never shows hundredths.
static std::string clockText(uint32_t ms, bool fine) {
  char b[24];
  const unsigned s = ms / 1000;
  if (s >= 3600) snprintf(b, sizeof b, "%u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
  else if (fine) snprintf(b, sizeof b, "%02u:%02u.%02u", s / 60, s % 60, (unsigned)(ms / 10 % 100));
  else snprintf(b, sizeof b, "%u:%02u", s / 60, s % 60);
  return b;
}

static std::string dayName(int weekday, int day, int month) {
  static const char* days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char* months[] = {"January", "February", "March", "April", "May", "June",
                                 "July", "August", "September", "October", "November", "December"};
  return std::string(days[weekday % 7]) + " " + std::to_string(day) + " " + months[(month + 11) % 12];
}

static std::string dayName(int64_t t, int64_t today) {
  const int64_t day = dayStart(t);
  if (day == today) return "Today";
  if (day == nextDay(today)) return "Tomorrow";
  time_t v = t;
  tm l;
  localtime_r(&v, &l);
  return dayName(l.tm_wday, l.tm_mday, l.tm_mon + 1);
}

static std::string hourText(int64_t t) {
  time_t v = t;
  tm l;
  localtime_r(&v, &l);
  char b[16];
  snprintf(b, sizeof b, "%d:%02d", l.tm_hour, l.tm_min);
  return b;
}

bool Ui::begin() {
  c_.setPsram(true);
  c_.setColorDepth(16);
  if (!c_.createSprite(kScreen, kScreen)) return false;
  const std::pair<const uint8_t*, size_t> src[] = {
      {font_s, sizeof font_s}, {font_m, sizeof font_m}, {font_xl, sizeof font_xl}, {font_icon, sizeof font_icon},
      {font_l, sizeof font_l}};
  for (int i = 0; i < kFonts; i++) {
    data_[i] = std::make_unique<lgfx::PointerWrapper>(src[i].first, src[i].second);
    fonts_[i] = std::make_unique<lgfx::VLWfont>();
    if (!fonts_[i]->loadFont(data_[i].get())) return false;
  }
  return true;
}

// ---- Text ------------------------------------------------------------------------------------

void Ui::font(FontId f, uint32_t color) {
  c_.setFont(fonts_[f].get());
  c_.setTextColor(rgb(color));
}

static void popChar(std::string& s) {  // removes one UTF-8 character
  while (!s.empty() && ((uint8_t)s.back() & 0xC0) == 0x80) s.pop_back();
  if (!s.empty()) s.pop_back();
}

std::string Ui::fitText(const std::string& s, int maxWidth) {
  if (c_.textWidth(s.c_str()) <= maxWidth) return s;
  std::string t = s;
  while (!t.empty() && c_.textWidth((t + "…").c_str()) > maxWidth) popChar(t);
  while (!t.empty() && t.back() == ' ') t.pop_back();
  return t + "…";
}

void Ui::text(const std::string& s, int x, int y, int maxWidth, FontId f, uint32_t color, textdatum_t d) {
  font(f, color);
  c_.setTextDatum(d);
  c_.drawString(fitText(s, maxWidth).c_str(), x, y);
}

// Agents like to write Markdown and emoji. Neither works on this screen.
static std::string plain(const std::string& in) {
  std::string out;
  for (size_t i = 0; i < in.size();) {
    uint8_t b = in[i];
    int n = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
    if (i + n > in.size()) break;
    uint32_t cp = n == 1 ? b : n == 2 ? b & 31 : n == 3 ? b & 15 : b & 7;
    for (int k = 1; k < n; k++) cp = cp << 6 | (in[i + k] & 63);
    if (cp == '*' || cp == '`' || cp == '#') {
    } else if (cp == 0xA0 || cp == 0x202F || cp == '\t') out += ' ';
    else if (cp == 0x2011) out += '-';
    else if (cp < 0x180 || cp == 0x2013 || cp == 0x2014 || cp == 0x2018 || cp == 0x2019 || cp == 0x201C || cp == 0x201D ||
             cp == 0x2022 || cp == 0x2026 || cp == 0x20AC || cp == 0x2122 || cp == 0x2192)
      out.append(in, i, n);
    i += n;
  }
  return out;
}

std::vector<std::string> Ui::wrap(const std::string& s, int maxWidth) {
  std::vector<std::string> lines;
  std::string line, word;
  auto flushWord = [&] {
    if (word.empty()) return;
    std::string t = line.empty() ? word : line + " " + word;
    if (c_.textWidth(t.c_str()) <= maxWidth) {
      line = t;
    } else {
      if (!line.empty()) lines.push_back(line);
      while (c_.textWidth(word.c_str()) > maxWidth) {  // a word longer than the line, such as a link
        std::string part = word;
        while (part.size() > 1 && c_.textWidth(part.c_str()) > maxWidth) popChar(part);
        if (part.empty()) break;
        lines.push_back(part);
        word.erase(0, part.size());
      }
      line = word;
    }
    word.clear();
  };
  for (char ch : s) {
    if (ch == ' ' || ch == '\n') {
      flushWord();
      if (ch == '\n' && !line.empty()) {
        lines.push_back(line);
        line.clear();
      }
    } else if (ch != '\r') {
      word += ch;
    }
  }
  flushWord();
  if (!line.empty()) lines.push_back(line);
  return lines;
}

// ---- Pages -----------------------------------------------------------------------------------

void Ui::drawDots() {
  const std::string shown = row.shown();
  const int n = shown.size();
  for (int i = 0; i < n; i++) {
    const float a = (90 + (n - 1) * 3.0f - i * 6.0f) * (float)M_PI / 180;
    const int x = C + (int)lroundf(cosf(a) * 220), y = C + (int)lroundf(sinf(a) * 220);
    const bool here = shown[i] == kPageIds[page_];
    c_.fillSmoothCircle(x, y, here ? 5 : 3, rgb(here ? theme::text : theme::faint));
  }
}

// What comes today, under the first line of the clock page. When there is more than one thing they take turns.
std::string Ui::dayLine() const {
  if (!dev_.clockValid) return "";
  const int64_t t = time(nullptr);
  std::vector<std::string> all;
  for (auto& e : m_.controls)
    if (isBarrier(e) && e.isOn() && e.since && t - e.since >= kLongOpenS && t - e.since < 7 * 86400) {
      const int64_t m = (t - e.since) / 60;
      all.push_back("Open for " + (m < 60 ? std::to_string(m) + " minutes" : m < 120 ? "an hour" : m < 48 * 60 ? std::to_string(m / 60) + " hours" : std::to_string(m / 1440) + " days"));
      break;
    }
  for (auto& a : m_.appointments)
    if (!a.allDay && a.start > t && a.start - t < 3 * 3600) {
      all.push_back(hourText(a.start) + "  " + plain(a.title));
      break;
    }
  if (const RainOutlook r = rainOutlook(m_.weather, t); r.from && r.from - t < kRainSoonS) {
    const std::string what = r.snow ? "Snow" : "Rain";
    all.push_back(!r.now(t) ? what + " from " + hourText(r.from) : r.until ? what + " until " + hourText(r.until) : what + " for hours");
  }
  return all.empty() ? "" : all[plat::ms() / 5000 % all.size()];
}

void Ui::drawHome() {
  if (pet.roomOpen()) {
    drawPetRoom(c_, pet, plat::ms(), [this](const char* s, int x, int y, int maxWidth, int size, uint32_t color) {
      text(s, x, y, maxWidth, size == 0 ? Small : size == 1 ? Medium : Large, color);
    });
    return;
  }
  drawWick(C, 88, 140, homeHat());
  char b[16];
  if (dev_.clockValid) snprintf(b, sizeof b, "%d:%02d", dev_.hour, dev_.minute);
  else snprintf(b, sizeof b, "--:--");
  text(b, C, 208, 420, Large, theme::text);
  if (dev_.clockValid) text(dayName(dev_.weekday, dev_.day, dev_.month), C, 280, 380, Medium, theme::dim);
  // What deserves attention: doors that are open, then how many lights are on.
  std::string open;
  int lights = 0;
  for (auto& e : m_.controls) {
    if (isBarrier(e) && e.isOn()) open = open.empty() ? e.name + " is open" : "Several doors are open";
    if (e.domain() == "light" && e.isOn()) lights++;
  }
  std::string status, more;
  uint32_t color = theme::dim;
  // Something that is set up but cannot be reached. The PC with Claude is often off, so that one only counts if nothing works.
  const bool hermes = m_.hermes == LinkState::Online, claude = m_.claude == LinkState::Online, ha = m_.ha == HaState::Online;
  const bool noHa = cfg_.hasHa() && !ha && (!m_.haWhy.empty() || m_.ha == HaState::BadToken);
  const bool noHermes = cfg_.hasHermes() && !hermes && (!m_.hermesWhy.empty() || m_.hermes == LinkState::Denied);
  if (m_.net == NetState::Ready && open.empty() && (noHa || noHermes)) {
    status = noHa && noHermes ? "Nothing reached yet" : noHa ? "No Home Assistant" : "No Hermes";
    std::string works = ha ? "Home Assistant" : hermes ? "Hermes" : claude ? "Claude" : "";
    if (!works.empty()) more = works + " works";
    else if (noHa) more = m_.ha == HaState::BadToken ? "ha_token is not valid" : m_.haWhy;
    else more = m_.hermesWhy;
    color = theme::warn;
  } else if (ha) {
    status = !open.empty() ? open : lights == 0 ? "All lights off" : lights == 1 ? "1 light on" : std::to_string(lights) + " lights on";
    color = !open.empty() ? theme::warn : lights ? theme::accent : theme::dim;
    if (!m_.listLoaded || m_.controls.empty()) status = "Connected";
  } else if (m_.ha == HaState::NotSetUp && m_.net == NetState::Ready) {
    status = m_.chats.empty() || m_.hermes == LinkState::Online || m_.claude == LinkState::Online ? "Connected" : "Looking for your agents";
  } else {
    status = m_.net == NetState::WifiConnecting         ? m_.wifiReason ? "Wi-Fi dropped, code " + std::to_string(m_.wifiReason) : "Connecting to Wi-Fi"
             : m_.net == NetState::WifiFailed           ? "No known Wi-Fi, swipe down"
             : m_.net == NetState::TailscaleConnecting  ? "Connecting to Tailscale"
             : m_.net == NetState::TailscaleFailed      ? "Tailscale refused this device"
                                                        : "Looking for Home Assistant";
  }
  const bool trouble = color == theme::warn;  // that goes before what Wick has to say
  if (const char* says = pet.line(); *says && !trouble && ha + hermes + claude > 0) status = says, color = theme::text;
  if (playing() && !note_.empty()) status = note_, color = theme::text, more.clear();
  if (const std::string t = timerLine(); !t.empty()) more = t;
  if (more.empty() && stopwatch.running()) more = "Stopwatch " + clockText(stopwatch.elapsed(plat::ms()), false);
  if (more.empty()) more = dayLine();
  if (currentAsk()) status = "An agent waits for you", color = theme::warn, more.clear();
  text(status, C, more.empty() ? 330 : 320, 360, Medium, color);
  if (!more.empty()) text(more, C, 352, 340, Small, theme::dim);
  const std::string alarm = alarmLine();
  const int bx = alarm.empty() ? C : C - 54;
  if (!alarm.empty()) {
    text(ICON_ALARM, C + 28, 388, 60, Icon, theme::accent);
    text(alarm, C + 48, 388, 90, Small, theme::dim, middle_left);
  }
  if (dev_.battery >= 0) {
    std::string pct = std::to_string(dev_.battery) + "%";
    uint32_t bc = dev_.battery <= 15 && !dev_.charging ? theme::bad : theme::dim;
    text(dev_.charging ? ICON_BATTERY_CHARGING : ICON_BATTERY, bx - 26, 388, 60, Icon, bc);
    text(pct, bx - 4, 388, 100, Small, bc, middle_left);
  }
  drawDots();
}

int Ui::maxScroll(int rows) const { return std::max(0, kListTop + rows * kRowStep - (kScreen - 80)); }

void Ui::drawControls() {
  if (!m_.listLoaded || m_.controls.empty()) {
    drawWick(C, 130, 180);
    text(m_.listLoaded ? "Nothing to show yet" : m_.ha == HaState::NotSetUp ? "Home Assistant is not set up" : "Waiting for Home Assistant", C, 230, 380, Medium, theme::text);
    if (!m_.listLoaded && m_.ha != HaState::NotSetUp) text(m_.haWhy, C, 268, 400, Small, theme::dim);
    if (m_.listLoaded) {
      text("Give your lights and garage door", C, 274, 400, Small, theme::dim);
      text("the label \"" + cfg_.haLabel + "\" in Home Assistant", C, 302, 400, Small, theme::dim);
    }
    drawDots();
    return;
  }
  int n = m_.controls.size();
  scroll_ = std::clamp(scroll_, 0, maxScroll(n));
  uint32_t now = plat::ms();
  for (int i = 0; i < n; i++) {
    const Entity& e = m_.controls[i];
    int y = kListTop + i * kRowStep - scroll_, mid = y + kRowH / 2;
    if (y > kScreen || y + kRowH < 0) continue;
    int edge = mid < C ? y + 12 : y + kRowH - 12;  // the corner nearest the rim decides the width
    int hw = std::min(204, halfWidth(edge));
    if (hw < 70) continue;
    bool on = e.isOn(), barrier = isBarrier(e);
    uint32_t tone = !e.available() ? theme::faint : barrier && on ? theme::warn : on ? theme::accent : theme::dim;
    c_.fillSmoothRoundRect(C - hw, y, hw * 2, kRowH, kRowH / 2, rgb(on ? theme::cardOn : theme::card));
    if (i == focus_) c_.drawRoundRect(C - hw, y, hw * 2, kRowH, kRowH / 2, rgb(theme::text));
    c_.fillSmoothCircle(C - hw + kRowH / 2, mid, 28, rgb(on ? tone : theme::line));
    text(iconFor(e), C - hw + kRowH / 2, mid, 60, Icon, on ? theme::bg : tone);
    int tx = C - hw + kRowH + 6, tw = hw * 2 - kRowH - 30;
    text(e.name, tx, mid - 14, tw, Medium, e.available() ? theme::text : theme::dim, middle_left);
    bool confirm = confirmId_ == e.id && (int32_t)(confirmUntil_ - now) > 0;
    bool closes = e.state == "open" || e.state == "unlocked";
    std::string st = confirm ? (e.domain() == "lock" ? "Tap again to unlock" : closes ? "Tap again to close" : "Tap again to open")
                             : stateText(e);
    text(st, tx, mid + 16, tw, Small, confirm ? theme::warn : tone, middle_left);
  }
  // Title on a black band, so rows slide under it.
  c_.fillRect(0, 0, kScreen, 76, TFT_BLACK);
  if (playing() && !shotBig_) drawWick(C, 40, 72);
  else text("Home", C, 48, 200, Medium, theme::dim);
  c_.fillRect(0, kScreen - 30, kScreen, 30, TFT_BLACK);
  drawDots();
}

bool Ui::openDial(const std::string& id) {
  for (auto& e : m_.controls) {
    if (e.id != id || !e.available()) continue;
    std::string d = e.domain();
    if (d == "light" && e.dimmable) {
      dialValue_ = e.brightness >= 0 ? e.brightness / 2.55f : 0;
      dialMin_ = 0, dialMax_ = 100, dialStep_ = 1;
    } else if (d == "climate" && !isnan(e.target)) {
      dialValue_ = e.target, dialMin_ = e.minTemp, dialMax_ = e.maxTemp, dialStep_ = 0.5f;
    } else if (d == "media_player" && !isnan(e.volume)) {
      dialValue_ = e.volume * 100, dialMin_ = 0, dialMax_ = 100, dialStep_ = 1;
    } else if (d == "cover" && !isBarrier(e) && !isnan(e.position)) {
      dialValue_ = e.position, dialMin_ = 0, dialMax_ = 100, dialStep_ = 1;
    } else {
      return false;
    }
    dialId_ = id;
    dialDragging_ = false;
    return true;
  }
  return false;
}

void Ui::drawDial() {
  const Entity* e = nullptr;
  for (auto& x : m_.controls)
    if (x.id == dialId_) e = &x;
  if (!e) {
    dialId_.clear();
    return drawControls();
  }
  std::string d = e->domain();
  if (!dialDragging_) {  // follow changes made elsewhere
    if (d == "light") dialValue_ = e->brightness >= 0 ? e->brightness / 2.55f : 0;
    if (d == "climate" && !isnan(e->target)) dialValue_ = e->target;
    if (d == "media_player" && !isnan(e->volume)) dialValue_ = e->volume * 100;
    if (d == "cover" && !isnan(e->position)) dialValue_ = e->position;
  }
  float f = std::clamp((dialValue_ - dialMin_) / std::max(0.1f, dialMax_ - dialMin_), 0.0f, 1.0f);
  c_.fillArc(C, C, 214, 184, 135, 405, rgb(theme::card));
  auto cap = [&](float deg, int r, uint32_t col) {
    float a = deg * (float)M_PI / 180;
    c_.fillSmoothCircle(C + (int)lroundf(cosf(a) * 199), C + (int)lroundf(sinf(a) * 199), r, rgb(col));
  };
  cap(135, 15, f > 0 ? theme::accent : theme::card);
  cap(405, 15, theme::card);
  if (f > 0.002f) c_.fillArc(C, C, 214, 184, 135, 135 + 270 * f, rgb(theme::accent));
  cap(135 + 270 * f, 21, theme::text);
  text(iconFor(*e), C, 128, 60, Icon, e->isOn() ? theme::accent : theme::dim);
  text(number(dialValue_, d == "climate" ? 1 : 0) + (d == "climate" ? "°" : "%"), C, 226, 330, Large, theme::text);
  text(e->name, C, 304, 280, Medium, theme::dim);
  text("Tap to go back", C, 392, 200, Small, theme::faint);
}

void Ui::sendDial() {
  std::string d = dialId_.substr(0, dialId_.find('.'));
  std::string v = number(dialValue_, 1);
  if (d == "light") {
    if (dialValue_ < 1) ha_.callService("light", "turn_off", dialId_);
    else ha_.callService("light", "turn_on", dialId_, "{\"brightness_pct\":" + number(dialValue_) + "}");
  } else if (d == "climate") {
    ha_.callService("climate", "set_temperature", dialId_, "{\"temperature\":" + v + "}");
  } else if (d == "media_player") {
    ha_.callService("media_player", "volume_set", dialId_, "{\"volume_level\":" + number(dialValue_ / 100, 2) + "}");
  } else if (d == "cover") {
    ha_.callService("cover", "set_cover_position", dialId_, "{\"position\":" + number(dialValue_) + "}");
  }
}

void Ui::fitMap() {
  double a0 = 90, a1 = -90, o0 = 180, o1 = -180;
  bool any = false;
  auto add = [&](double lat, double lon) {
    a0 = std::min(a0, lat), a1 = std::max(a1, lat), o0 = std::min(o0, lon), o1 = std::max(o1, lon);
    any = true;
  };
  if (person_ >= 0 && person_ < (int)m_.trackers.size() && m_.trackers[person_].hasPosition) {
    map_.setView(m_.trackers[person_].lat, m_.trackers[person_].lon, 15);
    mapFitted_ = true;
    return;
  }
  if (m_.hasHome) add(m_.homeLat, m_.homeLon);
  for (auto& t : m_.trackers)
    if (t.hasPosition) add(t.lat, t.lon);
  if (any) {
    map_.fit(a0, a1, o0, o1);
    mapFitted_ = true;
  }
}

void Ui::nextPerson() {  // -1 shows everyone; people without a location are skipped
  int n = m_.trackers.size();
  do person_++;
  while (person_ < n && !m_.trackers[person_].hasPosition);
  if (person_ >= n) person_ = -1;
}

static constexpr int kBackY = 42;

void Ui::drawBack() {
  c_.fillSmoothCircle(C, kBackY, 27, rgb(theme::card));
  text(ICON_CHEVRON_LEFT, C - 1, kBackY, 60, Icon, theme::text);
}

void Ui::drawMap() {
  if (!mapFitted_) fitMap();
  if (!mapFitted_) {
    drawWick(C, 160, 170);
    text(m_.ha == HaState::Online ? "No locations in Home Assistant" : m_.ha == HaState::NotSetUp ? "Home Assistant is not set up" : "Waiting for Home Assistant", C, 270, 400, Medium,
         theme::dim);
    if (m_.ha != HaState::Online) text(m_.haWhy, C, 308, 400, Small, theme::dim);
    drawBack();
    return;
  }
  map_.draw(c_);
  int x, y;
  if (m_.hasHome) {
    map_.project(m_.homeLat, m_.homeLon, x, y);
    c_.fillSmoothCircle(x, y, 22, rgb(theme::text));
    text(ICON_HOME, x, y, 60, Icon, theme::bg);
  }
  int count = m_.trackers.size();
  for (int k = 0; k < count; k++) {
    int i = person_ >= 0 ? (person_ + 1 + k) % count : k;  // the selected one is drawn last, on top
    const Entity& t = m_.trackers[i];
    if (!t.hasPosition) continue;
    map_.project(t.lat, t.lon, x, y);
    uint32_t col = theme::people[i % 6];
    int r = i == person_ ? 28 : 23;
    c_.fillTriangle(x - 10, y - 12, x + 10, y - 12, x, y, rgb(theme::text));
    c_.fillSmoothCircle(x, y - 12 - r, r, rgb(theme::text));
    c_.fillSmoothCircle(x, y - 12 - r, r - 4, rgb(col));
    std::string initial = t.name.substr(0, 1);
    if (!initial.empty() && ((uint8_t)initial[0] & 0xE0) == 0xC0) initial = t.name.substr(0, 2);
    text(initial, x, y - 11 - r, 40, Medium, theme::bg);
  }
  drawBack();
  // Zoom buttons left and right, a name bar at the bottom.
  for (int side : {-1, 1}) {
    int bx = C + side * 194;
    c_.fillSmoothCircle(bx, C, 27, rgb(theme::card));
    text(side < 0 ? ICON_MINUS : ICON_PLUS, bx, C, 60, Icon, theme::text);
  }
  std::string who = "Everyone", where;
  if (person_ >= 0 && person_ < count) {
    who = m_.trackers[person_].name;
    where = m_.trackers[person_].hasPosition ? titleCase(m_.trackers[person_].state) : "No location";
    if (where == "Not home") where = "Away";
  }
  c_.fillSmoothRoundRect(C - 125, 352, 250, 62, 31, rgb(theme::card));
  text(who, C, where.empty() ? 383 : 372, 210, Medium, theme::text);
  if (!where.empty()) text(where, C, 398, 210, Small, theme::dim);
  text(map_.attribution(), C, 432, 200, Small, theme::dim);
}

int* Ui::scroller() {
  if (wifiPage_ != WifiPage::Closed) return wifiPage_ == WifiPage::List ? &wifiScroll_ : nullptr;
  return page_ == Controls ? &scroll_ : page_ == Agents ? &chatScroll_ : page_ == Timer ? &lapScroll_
         : page_ == Calendar ? &calScroll_ : page_ == Nearby && near_ == Near::List ? &nearScroll_ : page_ == Nearby && near_ == Near::Details ? &detailScroll_ : page_ == Nearby && near_ == Near::Safari ? &safariScroll_ : page_ == Network && !networkEmpty() ? (netOpen_ ? &netDetailScroll_ : &netScroll_) : nullptr;
}

void Ui::drawDigits(const std::string& s, int y, uint32_t color, int cx) {  // each digit gets the same room, so nothing trembles
  font(Digits, color);
  static int wide = 0, narrow = 0;
  if (!wide) {
    for (char d = '0'; d <= '9'; d++) wide = std::max<int>(wide, c_.textWidth(std::string(1, d).c_str()));
    narrow = c_.textWidth(":") + 2;
  }
  auto room = [](char ch) { return ch >= '0' && ch <= '9' ? wide : narrow; };
  int x = 0;
  for (char ch : s) x += room(ch);
  x = cx - x / 2;
  c_.setTextDatum(middle_center);
  for (char ch : s) {
    c_.drawString(std::string(1, ch).c_str(), x + room(ch) / 2, y);
    x += room(ch);
  }
}

void Ui::drawTimer() {
  const Stopwatch& w = stopwatch;
  const int n = w.laps().size(), top = 176, bottom = 326, lh = 32;
  drawDigits(clockText(w.elapsed(plat::ms()), true), 118, w.running() ? theme::text : w.used() ? theme::accent : theme::dim);
  if (!n) {
    drawWick(C, 240, 130);
    if (!w.used()) text("Left button: start and stop", C, 320, 380, Small, theme::faint);
  } else {
    int best = 0, worst = 0;
    for (int i = 1; i < n; i++) {
      if (w.lapTime(i) < w.lapTime(best)) best = i;
      if (w.lapTime(i) > w.lapTime(worst)) worst = i;
    }
    lapScroll_ = std::clamp(lapScroll_, 0, std::max(0, n * lh - (bottom - top)));
    c_.setClipRect(0, top, kScreen, bottom - top);
    for (int i = n - 1, y = top - lapScroll_ + lh / 2; i >= 0; i--, y += lh) {  // the newest first
      if (y < top - lh || y > bottom + lh) continue;
      const uint32_t color = n < 3 || best == worst ? theme::text : i == best ? theme::people[2] : i == worst ? theme::bad : theme::text;
      text("Lap " + std::to_string(i + 1), C - 172, y, 90, Small, theme::dim, middle_left);
      text(clockText(w.lapTime(i), true), C + 38, y, 130, Medium, color, middle_right);
      text(clockText(w.laps()[i], true), C + 172, y, 120, Small, theme::dim, middle_right);
    }
    c_.clearClipRect();
  }
  drawButtons(w.running() || !w.used() ? "Lap" : "Reset", w.running() ? "Stop" : "Start", w.running() ? theme::warn : theme::accent);
  drawDots();
}

// Setting up: the wanted angle. Then the angle now, with a needle along the edge that has to stay at the top.
void Ui::drawSharpen() {
  const Knife::State state = knife.state();
  const std::string want = std::to_string(screen.knifeAngle) + "°";
  if (state == Knife::Off) {
    drawWick(C, 84, 116);
    text("Knife angle per side", C, 156, 330, Small, theme::dim);
    text(want, C + 12, 222, 200, Large, theme::text);
    for (int side : {-1, 1}) {
      c_.fillSmoothCircle(C + side * kStepX, kStepY, 36, rgb(theme::card));
      text(side < 0 ? ICON_MINUS : ICON_PLUS, C + side * kStepX, kStepY, 60, Icon, theme::text);
    }
    text(motion ? "Lay the blade flat on the stone" : "No motion sensor found", C, 306, 390, Small, motion ? theme::dim : theme::warn);
    drawButtons(screen.knifeBuzz ? "Buzz on" : "Buzz off", "Zero", motion ? theme::accent : theme::line);
    drawDots();
    return;
  }
  if (state == Knife::Zeroing) {
    drawWick(C, 170, 200);
    text("Hold still", C, 304, 380, Medium, theme::text);
    text("blade flat on the stone", C, 340, 380, Small, theme::dim);
    drawDots();
    return;
  }
  const float off = knifeShown_ - screen.knifeAngle, away = fabsf(off);
  const uint32_t color = away <= kGood ? theme::people[2] : away <= kNear ? theme::accent : theme::warn;
  // 10 degrees to each side of the top, drawn wider than they are.
  static constexpr float kSpan = 10, kWide = 7.5f;
  c_.fillArc(C, C, 222, 200, 270 - kSpan * kWide, 270 + kSpan * kWide, rgb(theme::card));
  c_.fillArc(C, C, 222, 200, 270 - kGood * kWide, 270 + kGood * kWide, rgb(away <= kGood ? color : theme::line));
  const float a = (270 + std::clamp(off, -kSpan, kSpan) * kWide) * (float)M_PI / 180;
  c_.fillSmoothCircle(C + (int)lroundf(cosf(a) * 211), C + (int)lroundf(sinf(a) * 211), 17, rgb(color));
  char b[16];
  snprintf(b, sizeof b, "%.1f°", knifeShown_);
  text(b, C + 12, 206, 400, Large, color);
  text(away <= kGood ? "Just right" : off > kOnStone ? "Off the stone" : off < 0 ? "Raise the spine" : "Lower the spine", C, 290, 400, Medium, theme::text);
  text("Goal " + want, C, 328, 340, Small, theme::dim);
  if (knife.slope() > kSloped) text("Stone not level: don't turn the knife", C, 362, 340, Small, theme::warn);
  else text("Left button: zero again", C, 362, 340, Small, theme::faint);
  drawDots();
}

// ---- The computer ----------------------------------------------------------------------------

static constexpr uint32_t kLetGoMs = 60000;                      // the computer stays connected so long after leaving the page
static constexpr uint32_t kExitMs = 1200, kExitShownMs = 350;    // holding the right button ends the presentation
static constexpr int kTileW = 152, kTileH = 76;
enum { kMute, kPlay, kSofter, kLouder, kPresent, kRemoteKeys };

static void remoteTile(int which, int& x, int& y, int& w, int& h) {
  w = which == kPresent ? 2 * kTileW + 12 : kTileW, h = kTileH;
  x = which == kPresent ? C - w / 2 : which % 2 ? C + 6 : C - 6 - kTileW;
  y = which == kPresent ? 100 : which < kSofter ? 188 : 276;
}

int Ui::remoteAt(int px, int py) const {
  for (int i = 0; i < kRemoteKeys; i++) {
    int x, y, w, h;
    remoteTile(i, x, y, w, h);
    if (px >= x - 6 && px < x + w + 6 && py >= y - 6 && py < y + h + 6) return i;
  }
  return -1;
}

void Ui::drawRemote() {
  const PcState state = pc_.state();
  if (state != PcState::Connected) {
    const bool pairing = state == PcState::Pairing, failed = state == PcState::Failed;
    drawWick(C, 130, 180);
    text(failed ? "Bluetooth did not start" : pairing ? "Add me on your PC" : state == PcState::Looking ? "Looking for your PC" : "One moment",
         C, 246, 400, Medium, failed ? theme::warn : theme::text);
    text(failed ? pc_.why() : pairing ? std::string("Settings, Bluetooth, Add device") : state == PcState::Looking ? std::string("A PC that knows me connects by itself")
                                                                                             : std::string("Bluetooth is starting, this can take 10 seconds"), C, 282, 400,
         Small, theme::dim);
    if (failed) drawButtons("Restart", nullptr, 0);
    text("Swipe sideways to leave", C, 414, 280, Small, theme::faint);
    if (pairing) text("My name is Wick StopWatch", C, 308, 400, Small, theme::dim);
    if (state == PcState::Off || state == PcState::Starting) drawButtons("Back", nullptr, 0);
    if (pairing || state == PcState::Looking) drawButtons(pairing ? "Stop" : "New PC", nullptr, 0);
    drawDots();
    return;
  }
  text("Connected", C, 50, 180, Small, theme::people[2]);
  text("Other PC?", C, 76, 220, Small, theme::dim);
  static const struct { const char *icon, *name; } tiles[kRemoteKeys] = {
      {ICON_MICROPHONE_OFF, "Mute"}, {ICON_PLAY_PAUSE, "Play"}, {ICON_VOLUME_MINUS, "Softer"}, {ICON_VOLUME_PLUS, "Louder"},
      {ICON_PRESENTATION_PLAY, "Present"}};
  for (int i = 0; i < kRemoteKeys; i++) {
    int x, y, w, h;
    remoteTile(i, x, y, w, h);
    const bool main = i == kPresent, lit = i == pressedKey_;
    c_.fillSmoothRoundRect(x, y, w, h, h / 2, rgb(main ? theme::accent : lit ? theme::cardOn : theme::card));
    const uint32_t color = main ? theme::ink : theme::text;
    text(tiles[i].icon, main ? C - 60 : x + 36, y + h / 2, 60, Icon, main ? theme::ink : theme::accent);
    text(tiles[i].name, main ? C - 32 : x + 60, y + h / 2, w - 70, main ? Medium : Small, color, middle_left);
  }
  text("Left button: present", C, 380, 300, Small, theme::faint);
  text("Hold right: mute", C, 406, 260, Small, theme::faint);
  drawDots();
}

void Ui::drawPresent() {
  const uint32_t now = plat::ms();
  const bool there = pc_.state() == PcState::Connected;
  const uint32_t held = exitFrom_ ? now - exitFrom_ : 0;
  if (held > kExitShownMs) {
    const float part = std::min(1.0f, (held - kExitShownMs) / (float)(kExitMs - kExitShownMs));
    c_.fillArc(C, C, 226, 210, 270, 270 + 360 * part, rgb(theme::accent));
    text("Keep holding", C, 212, 380, Medium, theme::text);
    text("to stop presenting", C, 250, 380, Medium, theme::text);
    return;
  }
  char b[16] = "";
  if (dev_.clockValid) snprintf(b, sizeof b, "%d:%02d", dev_.hour, dev_.minute);
  text(there ? b : "PC not connected", C, 92, 330, Medium, there ? theme::dim : theme::warn);
  if (const int i = timers.ringing(); i >= 0) text("A timer ran out", C, 132, 330, Small, theme::accent);  // it rings afterwards
  text(clockText(now - presentFrom_, false), C, 200, 440, Large, there ? theme::text : theme::faint);
  if (slideAt_ && now - slideAt_ < 900) {
    const char* what = !slideSent_ ? "Not sent" : slideStep_ > 0 ? "Next" : "Back";
    text(what, C, 296, 300, Medium, slideSent_ ? theme::accent : theme::warn);
  }
  text(ICON_CHEVRON_LEFT, C - 118, 344, 60, Icon, theme::dim);
  text("Back", C - 72, 344, 100, Small, theme::dim);
  text("Next", C + 72, 344, 100, Small, theme::dim);
  text(ICON_CHEVRON_RIGHT, C + 118, 344, 60, Icon, theme::dim);
  text("Hold right to stop", C, 404, 260, Small, theme::faint);
}

void Ui::knock(int ms) {
  own_ = true;
  buzz(ms);
  own_ = false;
}

void Ui::startPresenting() {
  if (pc_.state() != PcState::Connected) return;
  presenting_ = true;
  presentFrom_ = plat::ms();
  exitFrom_ = slideAt_ = 0;
  down_ = false;
  coastAt_ = alertAt_ = 0;
  panel_ = pulling_ = menu_ = false;
  panelOpen_ = 0;
  repeatKey_ = -1;
  knock(40);
  dirty_ = true;
}

void Ui::stopPresenting() {
  knock(80);
  presenting_ = false;
  exitFrom_ = 0;
  dirty_ = true;
}

// Back goes at once. Next goes when the button is let go, because a long press must not turn a slide.
void Ui::presentButton(bool left, bool down, uint32_t at) {
  Lock l(m_.mutex);
  if (!presenting_) return;
  if (!left && down) exitFrom_ = std::max<uint32_t>(at, 1);
  const bool ended = !left && !down && exitFrom_ && at - exitFrom_ >= kExitMs;
  const bool next = !left && !down && exitFrom_ && !ended;
  if (!left && !down) exitFrom_ = 0;
  if (ended) return stopPresenting();
  dirty_ = true;
  if (!next && !(left && down)) return;
  slideStep_ = next ? 1 : -1;
  slideSent_ = pc_.press(next ? keys::right : keys::left);
  slideAt_ = std::max<uint32_t>(plat::ms(), 1);
  if (!slideSent_) knock(200);
}

void Ui::remoteKey(int which) {
  if (which < 0) return;
  if (which == kPresent) return startPresenting();
  const bool sent = which == kMute ? pc_.press(cfg_.pcMute)
                                   : pc_.media(which == kPlay ? keys::playPause : which == kSofter ? keys::volumeDown : keys::volumeUp);
  if (!sent) return;
  buzz(which == kMute ? 40 : 15);
  pressedKey_ = which;
  pressedAt_ = plat::ms();
  dirty_ = true;
}

void Ui::watchPc() {
  const uint32_t now = plat::ms();
  const PcState state = pc_.state();
  if (state != pcWas_) {
    if (page_ == Remote && state == PcState::Connected) knock(40);
    if (presenting_ && pcWas_ == PcState::Connected) knock(300);
    pcWas_ = state;
    dirty_ = true;
  }
  if (page_ == Remote) {
    pcLeftAt_ = 0;
    if (state == PcState::Off && now - pcAskedAt_ > 1500) pcAskedAt_ = now, pc_.want(true);  // it did not start the last time
  } else if (state != PcState::Off && !pcLeftAt_) pcLeftAt_ = std::max<uint32_t>(now, 1);
  else if (pcLeftAt_ && now - pcLeftAt_ > kLetGoMs) pc_.want(false), pcLeftAt_ = 0;
  if (pressedKey_ >= 0 && now - pressedAt_ > 250) pressedKey_ = -1, dirty_ = true;
  if (repeatKey_ >= 0 && !down_) repeatKey_ = -1;
  if (repeatKey_ >= 0 && (int32_t)(now - repeatAt_) >= 0) repeatAt_ = now + 110, remoteKey(repeatKey_);
  if (presenting_ && exitFrom_ && now - exitFrom_ >= kExitMs) stopPresenting();
}

void Ui::zeroKnife() {
  if (!motion) return;
  knife.zero();
  knifeWas_ = Knife::Zeroing;
  knifeOffAt_ = 0;
  dirty_ = true;
}

void Ui::changeKnifeAngle(int step) {
  screen.knifeAngle = std::clamp(screen.knifeAngle + step, Knife::kMin, Knife::kMax);
  buzz(15);
  dirty_ = true;
}

void Ui::watchKnife() {
  const Knife::State state = knife.state();
  if (state != knifeWas_) {
    if (knifeWas_ == Knife::Zeroing && state == Knife::Live) buzz(60);
    knifeWas_ = state;
    knifeShown_ = 0;
    dirty_ = true;
  }
  if (state != Knife::Live) return;
  const uint32_t now = plat::ms();
  const float angle = knife.angle(), off = fabsf(angle - screen.knifeAngle);
  if (fabsf(angle - knifeShown_) > 0.35f) {  // half degrees, that do not flicker between two
    knifeShown_ = roundf(angle * 2) / 2;
    dirty_ = true;
  }
  // Flat on the stone or lifted off to look at the edge is not a mistake.
  const bool drifted = off > kNear && off < kOnStone;
  if (!drifted) knifeOffAt_ = 0;
  else if (!knifeOffAt_) knifeOffAt_ = std::max<uint32_t>(now, 1);
  else if (screen.knifeBuzz && now - knifeOffAt_ > 300 && now - knifeBuzzAt_ > 1500) knifeBuzzAt_ = now, buzz(70);
}

void Ui::drawCalendar() {
  const int64_t now = time(nullptr), today = dayStart(now), tomorrow = nextDay(today);
  calList_.clear();
  if (dev_.clockValid)
    for (auto& a : m_.appointments)
      if (a.end > today || a.start >= today) calList_.push_back(a);
  if (calOpen_ >= (int)calList_.size()) calOpen_ = -1;
  if (calOpen_ >= 0) return drawAppointment(calList_[calOpen_]);
  calRows_.clear();
  if (calList_.empty()) {
    const bool set = m_.ha != HaState::NotSetUp, none = m_.calendars == 0;
    const bool free = m_.calendarLoaded && !none && dev_.clockValid;
    std::string head = !set ? "Home Assistant is not set up" : free ? "Nothing planned" : none ? "No calendar yet" : "Fetching your calendar";
    std::string more = !set ? "" : free ? "for the next two weeks" : none ? "Add it to Home Assistant first" : m_.calendarWhy.empty() ? m_.haWhy : m_.calendarWhy;
    drawWick(C, 150, 190);
    text(head, C, 276, 400, Medium, theme::text);
    text(more, C, 314, 380, Small, theme::dim);
    if (free) drawRemind();
    drawDots();
    return;
  }
  // First see how high everything is, so the scrolling can stop at the end.
  const int top = 76, bottom = kScreen - 34, dayH = 46, rowH = 70;
  int h = 14;
  int64_t day = 0;
  for (int i = 0; i < (int)calList_.size(); i++) {
    const int64_t d = std::max(today, dayStart(calList_[i].start));
    if (d != day) calRows_.push_back({h, dayH, -1 - i}), h += dayH, day = d;
    calRows_.push_back({h, rowH, i}), h += rowH;
  }
  if (calToNow_) {  // what is over already does not need to be the first thing on the screen
    calToNow_ = false;
    for (auto& r : calRows_)
      if (r.index >= 0 && calList_[r.index].end > now && !calList_[r.index].allDay) {
        calScroll_ = std::max(0, r.top - dayH - rowH);
        break;
      }
  }
  calScroll_ = std::clamp(calScroll_, 0, std::max(0, h + 70 - (bottom - top)));
  c_.setClipRect(0, top, kScreen, bottom - top);
  for (auto& r : calRows_) {
    const int y = top + r.top - calScroll_, mid = y + r.height / 2;
    if (y > bottom || y + r.height < top) continue;
    if (r.index < 0) {
      text(dayName(std::max(today, calList_[-1 - r.index].start), today), C, mid + 2, 330, Medium, theme::accent);
      continue;
    }
    const Appointment& a = calList_[r.index];
    const bool past = a.end <= now && !a.allDay, busy = a.start <= now && !past;
    const uint32_t tone = past ? theme::faint : theme::people[a.color % 6];
    if (busy && !a.allDay) c_.fillSmoothRoundRect(C - 186, y + 2, 372, r.height - 4, 22, rgb(theme::card));
    if (a.allDay || (a.start < today && a.end >= tomorrow)) {
      text("All day", C - 104, mid, 74, Small, theme::dim, middle_right);
    } else if (a.start < today) {
      text("until", C - 104, mid - 13, 74, Small, past ? theme::faint : theme::dim, middle_right);
      text(hourText(a.end), C - 104, mid + 11, 80, Medium, past ? theme::faint : theme::text, middle_right);
    } else {
      text(hourText(a.start), C - 104, mid - 13, 80, Medium, past ? theme::faint : theme::text, middle_right);
      if (a.end > a.start) text(hourText(a.end), C - 104, mid + 15, 74, Small, past ? theme::faint : theme::dim, middle_right);
    }
    c_.fillSmoothRoundRect(C - 92, y + 9, 6, r.height - 18, 3, rgb(tone));
    const std::string under = plain(!a.place.empty() ? a.place : m_.calendars > 1 ? a.calendar : "");
    const std::string title = a.title.empty() ? "Busy" : plain(a.title);
    text(title, C - 76, under.empty() ? mid : mid - 13, 254, Medium, past ? theme::faint : theme::text, middle_left);
    if (!under.empty()) text(under, C - 76, mid + 15, 248, Small, past ? theme::faint : theme::dim, middle_left);
  }
  c_.clearClipRect();
  drawRemind();
  drawDots();
}

// The top of the calendar. A tap changes it.
void Ui::drawRemind() {
  text("Calendar", C, 34, 200, Medium, theme::dim);
  text(screen.remind ? "Buzz " + std::to_string(screen.remind) + " min before" : "No buzz before", C, 60, 260, Small, screen.remind ? theme::accent : theme::faint);
}

void Ui::drawAppointment(const Appointment& a) {
  const int64_t today = dayStart(time(nullptr));
  const uint32_t tone = theme::people[a.color % 6];
  c_.fillSmoothRoundRect(C - 30, 66, 60, 6, 3, rgb(tone));
  text(plain(a.calendar), C, 94, 280, Small, tone);
  font(Medium, theme::text);
  auto lines = wrap(a.title.empty() ? "Busy" : plain(a.title), 370);
  if (lines.size() > 4) lines.resize(4), lines[3] += "…";
  int y = 170 - (int)lines.size() * 9;
  for (auto& l : lines) text(l, C, y, 390, Medium, theme::text), y += 34;
  y = std::max(y + 14, 236);
  // Whole days end at the midnight after the last one.
  const int64_t last = a.allDay ? std::max(a.start, dayStart(a.end - 1)) : a.end;
  const bool oneDay = dayStart(a.start) == dayStart(std::max(a.start, last - (a.allDay ? 0 : 1)));
  std::string when = dayName(a.start, today), hours = a.allDay ? "All day" : hourText(a.start);
  if (!oneDay) hours = (a.allDay ? "" : hours + " ") + "until " + dayName(last, today) + (a.allDay ? "" : " " + hourText(last));
  else if (!a.allDay && a.end > a.start) hours += " to " + hourText(a.end);
  text(when, C, y, 400, Medium, theme::accent);
  text(hours, C, y + 34, 400, Medium, theme::accent);
  y += 76;
  font(Small, theme::dim);
  auto place = wrap(plain(a.place), 330);
  if (place.size() > 3) place.resize(3);
  for (auto& l : place) text(l, C, y, 340, Small, theme::dim), y += 26;
  text("Tap to go back", C, 424, 190, Small, theme::faint);
}

int Ui::appointmentAt(int y) const {
  if (y < 76) return -1;
  for (auto& r : calRows_)
    if (r.index >= 0 && y >= 76 + r.top - calScroll_ && y < 76 + r.top - calScroll_ + r.height) return r.index;
  return -1;
}

void Ui::startStop(uint32_t at) {
  stopwatch.toggle(at);
  buzz(30);
  dirty_ = true;
}

void Ui::lapOrReset(uint32_t at) {
  if (stopwatch.running() ? !stopwatch.lap(at) : !stopwatch.used()) return;
  if (!stopwatch.running()) stopwatch.reset();
  lapScroll_ = 0;
  buzz(20);
  dirty_ = true;
}

bool Ui::isMe(const Entity& e) const {
  return cfg_.haMe.empty() ? !e.user.empty() && e.user == m_.haUser : e.id == cfg_.haMe;
}

void Ui::lookForMoves() {
  for (auto& t : m_.trackers) {
    if (!t.hasPosition || !t.available() || !movement_.seen(t.id, t.lat, t.lon, t.accuracy, plat::ms())) continue;
    // A person and their phone are both in the list when the phone has the label too.
    bool twice = std::any_of(m_.trackers.begin(), m_.trackers.end(), [&](const Entity& p) { return p.source == t.id; });
    if (screen.moves && !isMe(t) && !twice) movers_.push_back(t.id);
  }
}

// Tells who set off, once nothing else needs the attention.
void Ui::raiseAlert() {
  const uint32_t now = plat::ms();
  if (alertAt_ && now - alertAt_ > (alert_ == Alert::Move ? 20000 : 45000)) alertAt_ = 0, dirty_ = true;
  if (buzzAt_ && (int32_t)(now - buzzAt_) >= 0) {
    buzzAt_ = --buzzes_ > 0 ? now + 450 : 0;
    buzz(alert_ == Alert::Move ? 220 : 300);
  }
  // The bell goes before everything but slides, a timer that rings, and a sentence that is being spoken.
  if (rangAt_ && now - rangAt_ > 60000) rangAt_ = 0;
  if (rangAt_ && !presenting_ && !ringing() && m_.talk != Talk::Listening && voice_.state() != VoiceBox::State::Recording) {
    rangAt_ = 0;
    alertAt_ = std::max<uint32_t>(now, 1);
    alert_ = Alert::Door;
    buzzes_ = 3;
    buzzAt_ = now + 450;
    buzz(300);
    voice_.sample();
    tellApp("door", "Ding dong!", "Somebody is at the door");
    panel_ = false;
    shotMs_ = 0;
    dirty_ = true;
    wake();
  }
  if (alertAt_ && alert_ != Alert::Move) return;
  if (!presenting_ && !ringing() && !blocked() && m_.talk == Talk::None && voice_.state() != VoiceBox::State::Recording && now - soonAt_ > 1000) {
    soonAt_ = now;
    if (auto soon = comingUp(); !soon.empty()) {
      for (auto& i : soon) reminder.told(i);
      soon_ = std::move(soon);
      alertAt_ = std::max<uint32_t>(now, 1);
      alert_ = Alert::Soon;
      tellApp("soon", soon_[0].title[0] ? soon_[0].title : "Busy", "at " + hourText(soon_[0].start) + (soon_[0].place[0] ? ", " + std::string(soon_[0].place) : ""));
      buzzes_ = 2;
      buzzAt_ = now + 450;
      buzz(300);
      panel_ = false;
      shotMs_ = 0;
      dirty_ = true;
      wake();
      return;
    }
  }
  if (presenting_ || ringing() || sharpening() || movers_.empty() || wifiPage_ != WifiPage::Closed || m_.talk != Talk::None || blocked() || !dialId_.empty() || currentAsk()) return;
  std::vector<std::string> names;
  for (auto& id : movers_)
    for (auto& t : m_.trackers)
      if (t.id == id) names.push_back(t.name);
  alertId_ = movers_.size() == 1 ? movers_[0] : "";
  movers_.clear();
  if (names.empty()) return;
  alertWho_ = names[0];
  for (size_t i = 1; i < names.size(); i++) alertWho_ += (i + 1 == names.size() ? " and " : ", ") + names[i];
  alertAt_ = std::max<uint32_t>(now, 1);
  alert_ = Alert::Move;
  tellApp("move", alertWho_, alertId_.empty() ? "are on the move" : "is on the move");
  buzzes_ = 1;
  buzzAt_ = now + 450;
  buzz(220);
  panel_ = false;
  shotMs_ = 0;
  dirty_ = true;
  wake();
}

void Ui::ringDoor(const Entity& e) {
  if (dev_.clockValid && e.since && time(nullptr) - e.since > 60) return;  // the watch was away, and only hears it now
  rangAt_ = std::max<uint32_t>(plat::ms(), 1);
  note("doorbell");
}

std::vector<Reminder::Item> Ui::comingUp() const {
  if (!dev_.clockValid) return {};
  return reminder.due(m_.calendarLoaded ? &m_.appointments : nullptr, time(nullptr), screen.remind);
}

void Ui::keepReminder(Reminder::Save& s) {
  Lock l(m_.mutex);
  reminder.save(s, m_.calendarLoaded ? &m_.appointments : nullptr, time(nullptr));
}

int64_t Ui::wakeIn() {
  int64_t next = timers.next(plat::ms());
  if (!dev_.clockValid) return next;
  Lock l(m_.mutex);
  const int64_t t = time(nullptr);
  for (int64_t s : {alarms.next(t), reminder.next(m_.calendarLoaded ? &m_.appointments : nullptr, t, screen.remind)})
    if (s >= 0) next = next < 0 ? s * 1000 : std::min(next, s * 1000);
  return next;
}

void Ui::drawAlert() {
  if (alert_ == Alert::Soon && !soon_.empty()) {
    const Reminder::Item& i = soon_[0];
    const int64_t m = (i.start - time(nullptr) + 59) / 60;
    drawClip(c_, C, 120, 180, Clip::Appointment, plat::ms() - alertAt_);
    text(m <= 0 ? "Now" : m == 1 ? "In 1 minute" : "In " + std::to_string(m) + " minutes", C, 232, 400, Medium, theme::accent);
    font(Medium, theme::text);
    auto lines = wrap(i.title[0] ? plain(i.title) : "Busy", 380);
    if (lines.size() > 2) lines.resize(2), lines[1] += "…";
    int y = 270;
    for (auto& l : lines) text(l, C, y, 400, Medium, theme::text), y += 32;
    text(hourText(i.start) + (i.place[0] ? "  " + plain(i.place) : ""), C, y + 2, 360, Small, theme::dim);
    if (soon_.size() > 1) text("and " + std::to_string(soon_.size() - 1) + " more", C, y + 30, 300, Small, theme::dim);
    text("Tap for the calendar", C, 412, 230, Small, theme::faint);
    return;
  }
  if (alert_ == Alert::Door) {
    drawClip(c_, C, 180, 270, Clip::Doorbell, plat::ms() - alertAt_);
    text("Ding dong!", C, 348, 340, Medium, theme::accent);
    text("Somebody is at the door", C, 384, 360, Small, theme::text);
    return;
  }
  drawClip(c_, C, 168, 230, Clip::Spotted, plat::ms() - alertAt_);
  text(alertWho_, C, 314, 400, Medium, theme::text);
  text(alertId_.empty() ? "are on the move" : "is on the move", C, 348, 340, Medium, theme::accent);
  text("Tap for the map", C, 392, 260, Small, theme::dim);
}

const Ask* Ui::currentAsk() const {
  for (auto& a : m_.asks)
    if (!hidden_.count(a.id)) return &a;
  return nullptr;
}

void Ui::drawButtons(const char* no, const char* yes, uint32_t tone) {
  if (yes) {
    c_.fillSmoothRoundRect(C - 8 - kButtonW, kButtonY, kButtonW, kButtonH, kButtonH / 2, rgb(theme::card));
    c_.fillSmoothRoundRect(C + 8, kButtonY, kButtonW, kButtonH, kButtonH / 2, rgb(tone));
    text(no, C - 8 - kButtonW / 2, kButtonY + kButtonH / 2, kButtonW - 16, Medium, theme::text);
    text(yes, C + 8 + kButtonW / 2, kButtonY + kButtonH / 2, kButtonW - 16, Medium, theme::bg);
  } else {
    c_.fillSmoothRoundRect(C - kButtonW / 2, kButtonY, kButtonW, kButtonH, kButtonH / 2, rgb(theme::card));
    text(no, C, kButtonY + kButtonH / 2, kButtonW - 16, Medium, theme::text);
  }
}

int Ui::buttonAt(int x, int y) const {
  return abs(y - kButtonY - kButtonH / 2) > 42 || abs(x - C) > 150 || abs(x - C) < 6 ? 0 : x < C ? -1 : 1;
}

// A block of text that scrolls when it is too long. Returns its height.
int Ui::drawText(const std::string& s, int top, int bottom) {
  font(Medium, theme::text);
  auto lines = wrap(plain(s), 350);
  const int lh = 34, h = (int)lines.size() * lh, room = bottom - top;
  chatScroll_ = std::clamp(chatScroll_, -std::max(0, h - room), 0);
  int y = h < room ? top + (room - h) / 2 : top + chatScroll_;
  c_.setClipRect(0, top, kScreen, room);
  for (auto& l : lines) {
    if (y > top - lh && y < bottom) text(l, C, y + lh / 2, 370, Medium, theme::text);
    y += lh;
  }
  c_.clearClipRect();
  return h;
}

void Ui::drawTalk(uint32_t tone, Hat hat) {
  const Chat& chat = m_.chats[std::min<size_t>(m_.chat, m_.chats.size() - 1)];
  const std::string to = "To " + chat.agent + (chat.title.empty() ? "" : ": " + chat.title);
  if (m_.talk == Talk::Review) {
    drawWick(C, 52, 84, hat);
    text(to, C, 108, 330, Small, tone);
    drawText(m_.heard, 124, 298);
    text("Hold the left button to say it again", C, 316, 370, Small, theme::faint);
    drawButtons("Cancel", "Send", tone);
    return;
  }
  drawWick(C, 172, 220, hat);
  bool listening = m_.talk == Talk::Listening;
  if (listening) {
    c_.fillArc(C, C, 228, 220, 0, 360, rgb(theme::line));
    c_.fillArc(C, C, 228, 220, 270 - micLevel_ * 1.8f, 270 + micLevel_ * 1.8f, rgb(tone));
  }
  const bool early = listening && !m_.micReady;
  text(early ? "Not yet..." : listening ? "Listening" : "One moment", C, 306, 300, Medium, theme::text);
  text(to, C, 344, 350, Medium, tone);
  text(early ? "The microphone is starting" : listening ? "Let go to read it back" : "Writing down what you said", C, 382, 290, Small, theme::dim);
}

void Ui::drawAsk(const Ask& a) {
  std::string agent, title;
  for (auto& c : m_.chats)
    if (c.id == a.chat) agent = c.agent, title = c.title;
  uint32_t tone = agent == "Hermes" ? theme::hermes : theme::claude;
  drawWick(C, 48, 80, agent == "Hermes" ? Hat::Hermes : Hat::None);
  text(a.answer && agent == "Claude" ? "Allow " + a.title + "?" : a.title, C, 104, 320, Medium, tone);
  text(title, C, 130, 340, Small, theme::dim);
  drawText(a.text, 146, 330);
  if (a.answer) drawButtons("Deny", "Allow", tone);
  else drawButtons("Hide", nullptr, tone);
  text(a.answer ? "Right button: later" : a.id[0] == 'h' ? "Answer in Telegram" : "Answer on your computer", C, 420, 250, Small, theme::faint);
}

void Ui::drawAgents() {
  if (m_.chats.empty()) {
    drawWick(C, 146, 190);
    text("No agents set up yet", C, 264, 400, Medium, theme::text);
    text("Add Hermes or Claude to", C, 306, 380, Small, theme::dim);
    text("settings.toml, see the README", C, 334, 360, Small, theme::dim);
    drawDots();
    return;
  }
  const Chat& chat = m_.chats[std::min<size_t>(m_.chat, m_.chats.size() - 1)];
  bool hermes = chat.agent == "Hermes";
  Hat hat = hermes ? Hat::Hermes : Hat::None;
  uint32_t tone = hermes ? theme::hermes : theme::claude;
  if (m_.talk != Talk::None) return drawTalk(tone, hat);
  if (LinkState link = m_.link(); link != LinkState::Online || chat.id.size() < 2) {
    const char *head = "Looking for Hermes", *a = "Is it running on your server,", *b = "and is Tailscale Serve on?";
    if (link == LinkState::Denied) head = "Hermes said no", a = "Check hermes_token and", b = "webapp.public_url";
    if (!hermes) {
      head = "Looking for your PC", a = "bridge.py has to run there", b = "";
      if (link == LinkState::Denied) head = "Wrong bridge_token", a = "Copy it from bridge.py setup", b = "to settings.toml";
      if (link == LinkState::Online) head = "No Claude session", a = "Start one on your PC", b = "with bridge.py claude";
    }
    drawWick(C, 146, 190, hat);
    text(head, C, 264, 330, Medium, theme::text);
    text(a, C, 306, 340, Small, theme::dim);
    text(b, C, 334, 340, Small, theme::dim);
    if (link == LinkState::Offline) text(hermes ? m_.hermesWhy : m_.claudeWhy, C, 372, 330, Small, theme::faint);
    if (m_.chats.size() > 1) {
      text(ICON_CHEVRON_LEFT, C - 190, 264, 60, Icon, theme::dim);
      text(ICON_CHEVRON_RIGHT, C + 190, 264, 60, Icon, theme::dim);
    }
    drawDots();
    return;
  }
  if (const Ask* ask = currentAsk()) return drawAsk(*ask);
  const int top = 160, bottom = 392;
  const bool empty = m_.lines.empty();
  const int nameY = empty ? 196 : 112;
  if (empty) {
    text("Hold the left button and talk", C, 280, 380, Small, theme::dim);
    drawWick(C, 100, 160, hat);
  } else {
    font(Small, theme::text);
    struct Line { std::string s; bool me; };
    std::vector<Line> lines;
    for (auto& m : m_.lines) {
      for (auto& l : wrap(plain(m.text), 340)) lines.push_back({l, m.me});
      lines.push_back({"", false});
    }
    const int lh = 29;
    chatHeight_ = (int)lines.size() * lh;
    chatScroll_ = std::clamp(chatScroll_, 0, std::max(0, chatHeight_ - (bottom - top)));
    int y = chatHeight_ < bottom - top ? top : bottom - chatHeight_ + chatScroll_;
    c_.setClipRect(0, top, kScreen, bottom - top);
    for (auto& l : lines) {
      if (y > top - lh && y < bottom) text(l.s, C - 170, y + lh / 2, 350, Small, l.me ? tone : theme::text, middle_left);
      y += lh;
    }
    c_.clearClipRect();
    drawWick(C, 50, 92, hat);
  }
  text(chat.agent, C, nameY, 200, Medium, theme::text);
  text(chat.title, C, nameY + 28, 230, Small, theme::dim);
  if (m_.chats.size() > 1) {
    text(ICON_CHEVRON_LEFT, C - 140, nameY + 12, 60, Icon, theme::dim);
    text(ICON_CHEVRON_RIGHT, C + 140, nameY + 12, 60, Icon, theme::dim);
  }
  if (chat.busy) {
    int k = plat::ms() / 300 % 4;
    for (int i = 0; i < 3; i++) c_.fillSmoothCircle(C - 18 + i * 18, 416, 5, rgb(i < k ? tone : theme::line));
  } else if (!empty) {
    text(ICON_MICROPHONE, C, 416, 60, Icon, theme::dim);
  }
  drawDots();
}

bool Ui::blocked() const {
  return !m_.report.empty() || m_.net == NetState::NoConfig || m_.net == NetState::NeedsLogin;
}

void Ui::drawNotice() {
  if (!m_.report.empty()) {
    drawClip(c_, C, 66, 100, Clip::Error, plat::ms());
    text("I had to restart", C, 134, 340, Medium, theme::text);
    int y = 168;
    for (size_t at = 0; at < m_.report.size() && y < 380; y += 26) {
      size_t end = std::min(m_.report.find('\n', at), m_.report.size());
      text(m_.report.substr(at, end - at), C, y, 400, Small, theme::dim);
      at = end + 1;
    }
    text("Take a photo, then tap", C, 408, 300, Small, theme::warn);
    return;
  }
  if (m_.net == NetState::NeedsLogin && !m_.loginUrl.empty()) {
    text("Join your tailnet", C, 66, 260, Medium, theme::text);
    c_.fillRect(C - 134, 98, 268, 268, TFT_WHITE);
    c_.qrcode(m_.loginUrl.c_str(), C - 126, 106, 252, 3);
    text("Scan with your phone", C, 394, 310, Small, theme::dim);
    return;
  }
  bool token = !blocked();
  if (token && page_ == Map) drawBack();
  else if (token) drawDots();
  drawWick(C, 140, 200);
  text(token ? "Home Assistant said no" : m_.net == NetState::NeedsLogin ? "Asking Tailscale" : "Hello! I need settings", C,
       262, 400, Medium, theme::text);
  text(token ? "The access token is not valid." : m_.net == NetState::NeedsLogin ? "One moment" : "Connect USB and run setup.py", C,
       306, 400, Small, theme::dim);
}

void Ui::drawSlider(int row, int y, int value, int lo, int hi) {
  const int mid = y + kSetH / 2, hw = row ? 196 : 172, at = kSlideFrom - 38;
  const uint32_t color = value > 0 ? theme::accent : theme::faint;
  c_.fillSmoothRoundRect(C - hw, y, hw * 2, kSetH, kSetH / 2, rgb(theme::card));
  if (panelFocus_ == row) c_.drawRoundRect(C - hw, y, hw * 2, kSetH, kSetH / 2, rgb(theme::text));
  if (row) {
    text(ICON_VOLUME_HIGH, at, mid, 60, Icon, color);
  } else {
    c_.fillSmoothCircle(at, mid, 7, rgb(color));
    for (int i = 0; i < 8; i++) {
      const float a = i * (float)M_PI / 4;
      c_.drawWideLine(at + cosf(a) * 12, mid + sinf(a) * 12, at + cosf(a) * 16, mid + sinf(a) * 16, 1.5f, rgb(color));
    }
  }
  const int x = kSlideFrom + (kSlideTo - kSlideFrom) * (value - lo) / (hi - lo);
  c_.fillSmoothRoundRect(kSlideFrom - 6, mid - 6, kSlideTo - kSlideFrom + 12, 12, 6, rgb(theme::line));
  c_.fillSmoothRoundRect(kSlideFrom - 6, mid - 6, x - kSlideFrom + 12, 12, 6, rgb(color));
  c_.fillSmoothCircle(x, mid, sliding_ == row ? 20 : 16, rgb(theme::text));
}

void Ui::drawSettings() {
  const int top = (int)lroundf((panelOpen_ - 1) * kScreen);  // the panel hangs above the screen until it is pulled down
  c_.fillRect(0, 0, kScreen, top + kScreen, rgb(theme::bg));
  if (top) c_.fillRect(0, top + kScreen - 3, kScreen, 3, rgb(theme::line));
  text(version, C, top + 16, 130, Small, theme::faint);
  text("Settings", C, top + 42, 240, Medium, theme::text);
  drawSlider(0, top + kSetTop, screen.level, ScreenPower::kMinLevel, ScreenPower::kMaxLevel);
  drawSlider(1, top + kSetTop + kSetStep, screen.volume, 0, 100);
  const struct { const char *icon, *name; bool on; const char *yes, *no; bool now; } rows[kSetRows - kSetWifi - 1] = {
      {ICON_BATTERY_CHARGING, "Plugged in", screen.onPlugged, "Screen stays on", "Off after 30 s", dev_.plugged},
      {ICON_BATTERY, "On battery", screen.onBattery, "Stays on, drains fast", "Off after 30 s", !dev_.plugged},
      {ICON_SLEEP_OFF, "Stay awake", screen.awake, "No full sleep", "Sleeps in 5 min", screen.awake}};
  for (bool wifi : {true, false}) {
    const int y = top + kSetTop + kSetWifi * kSetStep, mid = y + kSetH / 2, w = 205, x = wifi ? C - w - 3 : C + 3;
    const std::string net = wifi_.current();
    const bool on = wifi ? !net.empty() : screen.moves;
    c_.fillSmoothRoundRect(x, y, w, kSetH, kSetH / 2, rgb(!wifi && on ? theme::cardOn : theme::card));
    if (panelFocus_ == (wifi ? kSetWifi : kSetMoves)) c_.drawRoundRect(x, y, w, kSetH, kSetH / 2, rgb(theme::text));
    text(wifi ? on ? ICON_WIFI : ICON_WIFI_OFF : ICON_WALK, x + 34, mid, 60, Icon, on ? theme::accent : theme::faint);
    text(wifi ? "Wi-Fi" : "Movement", x + 60, mid - 12, 134, Medium, theme::text, middle_left);
    text(wifi ? on ? net : "Not connected" : on ? "Alerts on" : "No message", x + 60, mid + 12, 128, Small, theme::dim, middle_left);
  }
  for (int i = kSetWifi + 1; i < kSetRows; i++) {
    const auto& w = rows[i - kSetWifi - 1];
    const int y = top + kSetTop + i * kSetStep, mid = y + kSetH / 2, hw = i == kSetRows - 1 ? 168 : i == kSetRows - 2 ? 196 : 208;
    c_.fillSmoothRoundRect(C - hw, y, hw * 2, kSetH, kSetH / 2, rgb(w.on ? theme::cardOn : theme::card));
    if (i == panelFocus_) c_.drawRoundRect(C - hw, y, hw * 2, kSetH, kSetH / 2, rgb(theme::text));
    text(w.icon, C - hw + 38, mid, 60, Icon, w.now ? theme::accent : theme::faint);
    text(w.name, C - hw + 66, mid - 12, hw * 2 - 166, Medium, theme::text, middle_left);
    text(w.on ? w.yes : w.no, C - hw + 66, mid + 12, hw * 2 - 166, Small, i == kSetWifi + 2 && w.on ? theme::warn : theme::dim, middle_left);
    const int sx = C + hw - 90;
    c_.fillSmoothRoundRect(sx, mid - 19, 68, 38, 19, rgb(w.on ? theme::accent : theme::line));
    c_.fillSmoothCircle(w.on ? sx + 49 : sx + 19, mid, 14, rgb(w.on ? theme::ink : theme::dim));
  }
  text("Swipe up to close", C, top + 417, 250, Small, theme::dim);
  c_.fillSmoothRoundRect(C - 32, top + 438, 64, 6, 3, rgb(theme::faint));
}

void Ui::closeSettings() {
  Lock l(m_.mutex);
  panel_ = pulling_ = menu_ = false;
  panelOpen_ = 0;
  dirty_ = true;
}

void Ui::letGo() {
  Lock l(m_.mutex);
  down_ = pulling_ = dialDragging_ = timerTurning_ = menuDown_ = false;
  menuDrag_ = -1;
  sliding_ = -1;
  repeatKey_ = -1;
}

void Ui::redPressed() {
  Lock l(m_.mutex);
  if (scanOn_ || !scanEndAt_ || plat::ms() - scanEndAt_ > kSlipMs) return;
  note("scan-again");  // pressing the red button squeezed another button or touched the glass
  if (page_ != Nearby) setPage(Nearby);
  startScan();
}

void Ui::inTheDark() {
  if (plat::ms() - soonAt_ > 1000) {
    soonAt_ = plat::ms();
    Lock l(m_.mutex);
    timers.tick(plat::ms());
    if (dev_.clockValid) alarms.tick(time(nullptr), presenting_);
    if (!comingUp().empty()) soonAt_ = 0, wake();
  }
  if (scanOn_ && !darkFrom_) darkFrom_ = std::max<uint32_t>(plat::ms(), 1);
  darkTill_ = plat::ms();
  if (!scanOn_ || plat::ms() - darkAt_ < 2000) return;
  darkAt_ = plat::ms();
  Lock l(m_.mutex);
  lookAround();
}

void Ui::slide(int row, int x) {
  const int lo = row ? 0 : ScreenPower::kMinLevel, hi = 100;
  const int v = std::clamp(lo + (x - kSlideFrom) * (hi - lo) / (kSlideTo - kSlideFrom), lo, hi);
  if (row) voice_.volume(screen.volume = v);
  else screen.level = v;
  dirty_ = true;
}

void Ui::flip(int row) {
  {
    Lock l(m_.mutex);
    if (!row) {  // with the buttons it goes up in steps, and after the brightest it starts again
      screen.level = screen.level >= ScreenPower::kMaxLevel ? 20 : std::min(screen.level / 20 * 20 + 20, ScreenPower::kMaxLevel);
    } else if (row == 1) {
      voice_.volume(screen.volume = screen.volume >= 100 ? 0 : std::min(screen.volume / 20 * 20 + 20, 100));
      voice_.sample();
    } else if (row == kSetWifi) {
      openWifi();
    } else {
      bool& s = row == kSetMoves ? screen.moves : row == 5 ? screen.awake : row == 4 ? screen.onBattery : screen.onPlugged;
      s = !s;
    }
    dirty_ = true;
  }
  if (row != 1) buzz(25);
  screenChanged();
}

bool Ui::update() {
  uint32_t now = plat::ms();
  if (now - lastFrame_ < (down_ || coastAt_ ? 15 : 40)) return false;
  if (down_ && !moved_ && !held_ && now - downAt_ > kHoldMs) {
    held_ = true;
    note("longpress");
    longPress(x0_, y0_);
  }
  if (page_ == Map && map_.consumeNewTiles()) dirty_ = true;
  Lock l(m_.mutex);
  if (m_.version != seen_) {
    seen_ = m_.version;
    dirty_ = true;
    if (!m_.toast.empty()) {
      toast_ = m_.toast;
      m_.toast.clear();
      toastUntil_ = now + 3500;
      play(m_.heardNothing ? Clip::Heardnothing : Clip::Error);
      m_.heardNothing = false;
    }
  }
  if (m_.talk != lastTalk_) {
    lastTalk_ = m_.talk;
    chatScroll_ = 0;
    if (m_.talk == Talk::Review) buzz(20);
    if (m_.talk != Talk::None && !shotBig_) shotMs_ = 0;
  }
  const Chat* chat = m_.chat < (int)m_.chats.size() ? &m_.chats[m_.chat] : nullptr;
  bool busyNow = chat && chat->busy;
  if (wasBusy_ && !busyNow && chat && chat->id == busyChat_) {  // the answer is complete
    if (toast_.empty() && page_ == Agents && !(playing() && shotBig_)) play(Clip::Done);
    buzz(30);
    tellApp("agent", chat->agent, m_.lines.empty() || m_.lines.back().me ? "is done" : m_.lines.back().text);
    pet.event(PetEvent::AnswerCame);
  }
  if (busyNow && (!wasBusy_ || chat->id != busyChat_)) busyAt_ = now;
  wasBusy_ = busyNow;
  busyChat_ = chat ? chat->id : "";
  if (const Ask* ask = currentAsk(); (ask ? ask->id : "") != askId_) {
    askId_ = ask ? ask->id : "";
    askAt_ = now;
    chatScroll_ = 0;
    dirty_ = true;
    if (ask) {
      tellApp("ask", ask->title, ask->text);
      shotMs_ = 0;
      buzz(120);
      panel_ = menu_ = false;
      wake();
      if (page_ == Home && wifiPage_ == WifiPage::Closed) setPage(Agents);
    }
  }
  if (m_.asks.empty()) hidden_.clear();
  livePet();
  react();
  watchTimers();
  raiseAlert();
  watchKnife();
  watchMeasure();
  watchPc();
  watchNearby();
  watchNetwork();
  watchWifi();
  watchMenu();
  if (panel_ && (blocked() || m_.talk != Talk::None)) panel_ = false;
  if (!pulling_ && panelOpen_ != (panel_ ? 1 : 0)) {
    float to = panel_ ? 1 : 0;
    panelOpen_ += (to - panelOpen_) * 0.4f;
    if (fabsf(panelOpen_ - to) < 0.02f) panelOpen_ = to;
    dirty_ = true;
  }
  if (coastAt_) {
    const uint32_t dt = std::min<uint32_t>(now - coastAt_, 100);
    const int pos = scroller() ? *scroller() : 0;
    coastAt_ = pos == coastPos_ || !dt ? 0 : now;  // it did not move any more: the end of the list
    coastPos_ = pos;
    if (coastAt_) scrollBy(speed_ * dt);
    speed_ *= expf(-(float)dt / 300);
  }
  bool shot = playing(), big = shot && shotBig_ && m_.talk == Talk::None;
  if (shot != wasPlaying_) dirty_ = true;
  if (!shot) note_.clear();
  wasPlaying_ = shot;
  if (page_ == Map && map_.loading() && now - lastFrame_ > 2000) dirty_ = true;  // try failed tiles again
  bool avatarVisible = wifiPage_ != WifiPage::Closed ? wifiPage_ == WifiPage::Net || wifiPage_ == WifiPage::Wait || shot || ringing() : page_ == Home || page_ == Agents || page_ == App || alertAt_ || (page_ == Alarm && !alarms.count()) || (page_ == Sharpen && knifeWas_ != Knife::Live) ||
                       (page_ == Remote && pcWas_ != PcState::Connected) || (page_ == Network && networkEmpty()) || (page_ == Nearby && ((near_ != Near::List && near_ != Near::Details && near_ != Near::Safari) || catching())) || (page_ == Timer && stopwatch.laps().empty()) ||
                       (page_ == Calendar && calList_.empty()) || blocked() || (page_ == Controls && m_.controls.empty()) || shot ||
                       (page_ == Map && !mapFitted_) || ringing();
  bool toastEnds = !toast_.empty() && (int32_t)(now - toastUntil_) > 0;
  if (toastEnds) toast_.clear();
  bool confirmEnds = !confirmId_.empty() && (int32_t)(now - confirmUntil_) > 0;
  if (confirmEnds) confirmId_.clear();
  bool frame = avatarVisible && panelOpen_ < 1 && now - lastFrame_ >= wickFrameMs();
  if (timing() && panelOpen_ < 1 && now - lastFrame_ >= 50) frame = true;
  if (page_ == Countdown && (timers.running() || trashAt_ || !timers.count() || voice_.state() != VoiceBox::State::Idle) &&
      now - lastFrame_ >= (voice_.state() == VoiceBox::State::Recording ? 60 : 200))
    frame = true;
  if (page_ == Alarm && (trashAt_ || voice_.state() != VoiceBox::State::Idle || (alarmOpen_ < 0 && now - lastFrame_ >= 5000)) && now - lastFrame_ >= (voice_.state() == VoiceBox::State::Recording ? 60 : 200)) frame = true;
  if (page_ == Measure && now - lastFrame_ >= 50) frame = true;
  if (presenting_) frame = now - lastFrame_ >= (exitFrom_ ? 40 : 200);
  if (covered()) frame = now - lastFrame_ >= (updating() ? 100 : wickFrameMs());  // a slow picture leaves more time for the update
  if (!dirty_ && !frame && !toastEnds && !confirmEnds) return false;
  dirty_ = false;
  lastFrame_ = now;
  c_.fillScreen(TFT_BLACK);
  if (drawUpdate()) return true;
  if (presenting_) {  // nothing may come over this
    drawPresent();
    return true;
  }
  if (ringing()) drawRinging();
  else if (blocked() || (m_.ha == HaState::BadToken && (page_ == Controls || page_ == Map || page_ == Calendar) && m_.talk == Talk::None)) drawNotice();
  else if (alertAt_) drawAlert();
  else if (big) drawClip(c_, C, C, 400, shot_, now - shotAt_, 0, shotHat_);
  else if (m_.talk != Talk::None) drawAgents();
  else if (wifiPage_ != WifiPage::Closed) drawWifi();
  else if (menu_) drawMenu();
  else if (!dialId_.empty()) drawDial();
  else if (page_ == Home) drawHome();
  else if (page_ == Controls) drawControls();
  else if (page_ == Map) drawMap();
  else if (page_ == Timer) drawTimer();
  else if (page_ == Countdown) drawTimers();
  else if (page_ == Alarm) drawAlarms();
  else if (page_ == App) drawApp();
  else if (page_ == Sharpen) drawSharpen();
  else if (page_ == Measure) drawMeasure();
  else if (page_ == Remote) drawRemote();
  else if (page_ == Nearby) drawNearby();
  else if (page_ == Network) drawNetwork();
  else if (page_ == Calendar) drawCalendar();
  else drawAgents();
  if (panelOpen_ > 0) drawSettings();
  if (!toast_.empty()) {
    font(Small, theme::text);
    auto lines = wrap(plain(toast_), 300);
    if (lines.size() > 3) lines.resize(3);
    int h = lines.size() * 28 + 32, y = C - h / 2;
    c_.fillSmoothRoundRect(C - 180, y, 360, h, 28, rgb(theme::bad));
    c_.fillSmoothRoundRect(C - 178, y + 2, 356, h - 4, 26, rgb(0x2A1416));
    for (size_t i = 0; i < lines.size(); i++) text(lines[i], C, y + 30 + i * 28, 320, Small, theme::text);
  }
  return true;
}

// ---- Input -----------------------------------------------------------------------------------

void Ui::setDevice(const DeviceStatus& d) {
  if (d.minute != dev_.minute || d.battery != dev_.battery || d.charging != dev_.charging || d.plugged != dev_.plugged || d.clockValid != dev_.clockValid)
    dirty_ = true;
  if (dev_.battery >= 0) {  // not at the first look
    if (d.charging != dev_.charging) play(d.charging ? Clip::Charging : Clip::Unplugged, false, d.charging ? 2 : 1);
    else if (d.charging && d.battery == 100 && dev_.battery < 100) play(Clip::Charged);
  }
  dev_ = d;
}

void Ui::setPage(int p) {
  if (p == Map && page_ != Map) mapFrom_ = page_;
  if (p == Calendar && page_ != Calendar) {
    calScroll_ = calDay_ = 0;
    calToNow_ = true;
    ha_.refreshCalendar();
  }
  calOpen_ = -1;
  closeWifi();
  if (pet.roomOpen()) pet.closeRoom();
  if (p != Sharpen) knife.stop();
  sensorsFor(p);
  if (p != Nearby) stopScan(ScanEnd::Page), near_ = Near::Start, newOnes_.clear(), closeSafari();
  if (p != Network) netOpen_ = 0;
  closeTimer();
  closeAlarm();
  menu_ = false;
  if (p == Remote) pcAskedAt_ = plat::ms(), pc_.want(true);
  else if (page_ == Remote) pc_.pair(false);
  page_ = p;
  coastAt_ = 0;
  dialId_.clear();
  confirmId_.clear();
  focus_ = -1;
  if (p == Countdown && !timers.count()) newTimer();
  dirty_ = true;
}

void Ui::stepPage(int step) {  // sideways on the map can only mean: away from it
  if (page_ == Map) leaveMap();
  else setPage(pageAfter(page_, step));
}

void Ui::openMap(int from) {
  setPage(Map);
  mapFrom_ = from;
}

void Ui::leaveMap() { setPage(mapFrom_); }

void Ui::holdBoth(uint32_t ms) {
  if (ms < kBothMs) {
    if (!ms) bothDone_ = false;
    return;
  }
  if (bothDone_) return;
  Lock l(m_.mutex);
  bothDone_ = true;
  if (blocked() || m_.talk != Talk::None || ringing()) return;
  panel_ = false;
  alertAt_ = 0;
  if (page_ == Map) leaveMap();
  else openMap(page_);
  note("map");
}

void Ui::nextPage(uint32_t at) {
  if (covered()) return uncover();
  if (ringing()) return hushRinging();
  if (reviewing()) return cancelHeard();
  Lock l(m_.mutex);
  if (blocked() || m_.talk != Talk::None) return;
  const bool again = rightAt_ && at - rightAt_ < kQuickMs;  // somebody who hurries through the pages
  rightAt_ = at;
  dirty_ = true;
  if (alertAt_) {
    alertAt_ = 0;
  } else if (panel_) {
    panel_ = false;
  } else if (menu_) {
    closeMenu();
  } else if (wifiPage_ != WifiPage::Closed) {
    wifiBack();
  } else if (pet.roomOpen()) {
    pet.closeRoom();
  } else if (page_ == Map) {
    leaveMap();
  } else if (const Ask* ask = page_ == Agents && !again ? currentAsk() : nullptr) {  // stays open on the computer
    hidden_.insert(ask->id);
    play(Clip::Later);
  } else if (!dialId_.empty()) {
    dialId_.clear();
  } else if (page_ == Calendar && calOpen_ >= 0) {
    calOpen_ = -1;
  } else if (page_ == Countdown && closesToList()) {
    closeTimer();
  } else if (page_ == Alarm && closesToAlarms()) {
    closeAlarm();
  } else if (askingApp()) {
    app->answer(false);
  } else if (page_ == Nearby && nearBack()) {
  } else if (page_ == Network && networkBack()) {
  } else {
    stepPage(1);
  }
}

void Ui::nextItem(uint32_t at) {
  if (covered()) return uncover();
  if (ringing()) return hushRinging();
  if (reviewing()) return sendHeard();
  if (alertAt_) {
    Lock l(m_.mutex);
    alertAt_ = 0;
    dirty_ = true;
    return;
  }
  if (panel_) {
    Lock l(m_.mutex);
    panelFocus_ = panelFocus_ == kSetWifi ? kSetMoves : panelFocus_ == kSetMoves ? kSetWifi + 1 : (panelFocus_ + 1) % kSetRows;
    dirty_ = true;
    return;
  }
  if (menu_) {
    Lock l(m_.mutex);
    return menuNext();
  }
  if (wifiPage_ != WifiPage::Closed) {
    Lock l(m_.mutex);
    if (typing()) joinWifi();
    return;
  }
  if (page_ == Agents) return agents_.selectChat(1);
  Lock l(m_.mutex);
  dirty_ = true;
  if (page_ == Controls && !m_.controls.empty() && dialId_.empty()) {
    focus_ = (focus_ + 1) % m_.controls.size();
    confirmId_.clear();
    scroll_ = std::clamp(kListTop + focus_ * kRowStep + kRowH / 2 - C, 0, maxScroll(m_.controls.size()));
  } else if (page_ == Map && !m_.trackers.empty()) {
    nextPerson();
    fitMap();
  } else if (page_ == Timer && m_.talk == Talk::None && !blocked()) {
    startStop(at);
  } else if (page_ == Countdown && m_.talk == Talk::None && !blocked()) {
    if (timerOpen_ >= 0) startTimer(at);
    else newTimer();
  } else if (page_ == App && m_.talk == Talk::None && !blocked()) {
    if (askingApp()) app->answer(true);
    else switchApp(), screenChanged();
  } else if (page_ == Alarm && m_.talk == Talk::None && !blocked()) {
    if (alarmOpen_ >= 0) alarmDone();
    else newAlarm();
  } else if (page_ == Sharpen && m_.talk == Talk::None && !blocked()) {
    zeroKnife();
  } else if (page_ == Measure && m_.talk == Talk::None && !blocked()) {
    measureMain();
  } else if (page_ == Network && m_.talk == Talk::None && !blocked()) {
    networkMain();
  } else if (page_ == Nearby && m_.talk == Talk::None && !blocked()) {
    if (catching()) tapCaught();
    else if (near_ == Near::Monster) openMonster(monsterAt_ + 1);
    else if (near_ == Near::Start) startScan();
    else if (near_ == Near::Radar || near_ == Near::List) near_ = near_ == Near::Radar ? Near::List : Near::Radar;
    else if (near_ == Near::Details) openFollow();
  } else if (page_ == Remote && m_.talk == Talk::None && !blocked()) {
    startPresenting();
  } else if (page_ == Calendar && m_.talk == Talk::None) {  // to the next day, and at the end back to today
    if (calOpen_ >= 0) return void(calOpen_ = -1);
    int to = 0;
    for (auto& r : calRows_)
      if (r.index < 0 && r.top - 14 > calScroll_ && !to) to = r.top - 14;
    if (calScroll_ && to == calDay_) to = 0;  // the last days may not be able to come up to the top
    calScroll_ = calDay_ = to;
  } else if (page_ == Home) {
    setPage(Agents);
  }
}

void Ui::activate(uint32_t at) {
  if (covered()) return uncover();
  if (ringing()) return hushRinging();
  if (panel_) {
    if (panelFocus_ >= 0) flip(panelFocus_);
    return;
  }
  if (menu_) {
    Lock l(m_.mutex);
    return menuGo(menuFocus_);
  }
  std::string id;
  {
    Lock l(m_.mutex);
    if (page_ == Timer && m_.talk == Talk::None && !blocked()) lapOrReset(at);
    if (page_ == Countdown && timerOpen_ >= 0 && m_.talk == Talk::None && !blocked()) timers.reset(timerOpen_), buzz(20), dirty_ = true;
    if (page_ == Remote && m_.talk == Talk::None && !blocked()) remoteKey(kMute);
    if (page_ == Nearby && scanOn_ && m_.talk == Talk::None && !blocked()) stopScan(ScanEnd::Stop), buzz(25);
    if (sharpening()) knife.stop(), buzz(25), dirty_ = true;
    if (page_ == Controls && focus_ >= 0 && focus_ < (int)m_.controls.size()) id = m_.controls[focus_].id;
  }
  if (!id.empty()) tapEntity(id);
}

void Ui::talkStart(uint32_t at) {
  if (covered()) return uncover();
  if (ringing()) return hushRinging();
  {
    Lock l(m_.mutex);
    if (blocked() || wifiPage_ != WifiPage::Closed) return;
    if (sharpening()) return zeroKnife();  // a press that took a little long, with a knife in the other hand
    alertAt_ = 0;
    closeMenu();
    if (const int place = page_ == Countdown ? timerOpen_ : page_ == Alarm && alarmOpen_ >= 0 ? Timers::kMax + alarmOpen_ : -1; place >= 0 && m_.talk == Talk::None && !panel_)
      return speak(place, std::max<int32_t>(plat::ms() - at - VoiceBox::kAfterPressMs, 1));
    setPage(Agents);
  }
  agents_.startListening();
}

void Ui::talkStop() { agents_.stopListening(); }

void Ui::speakCancel() { voice_.cancel(); }

void Ui::speakStop(uint32_t at) {
  if (voice_.state() == VoiceBox::State::Waking || voice_.state() == VoiceBox::State::Recording) voice_.stopRecording(at);
}

void Ui::sendHeard() {
  agents_.sendHeard();
  Lock l(m_.mutex);
  if (m_.talk == Talk::None) play(Clip::Sending), lastTalk_ = Talk::None, pet.event(PetEvent::MessageSent);
}

void Ui::cancelHeard() {
  agents_.cancelTalk();
  Lock l(m_.mutex);
  play(Clip::Cancel), lastTalk_ = Talk::None;
}

bool Ui::reviewing() {
  Lock l(m_.mutex);
  return m_.talk == Talk::Review;
}

void Ui::tapEntity(const std::string& id) {
  std::string domain, service;
  bool send = false;
  {
    Lock l(m_.mutex);
    dirty_ = true;
    for (auto& e : m_.controls) {
      if (e.id != id) continue;
      if (!e.available() && e.domain() != "scene" && e.domain() != "button" && e.domain() != "input_button") return;
      domain = e.domain();
      if (domain == "light" || domain == "switch" || domain == "input_boolean" || domain == "fan") service = "toggle";
      else if (domain == "cover") {
        // Say open or close instead of toggle, so a late or doubled press cannot do the opposite.
        service = e.state == "opening" || e.state == "closing" ? "stop_cover" : e.state == "open" ? "close_cover" : "open_cover";
      } else if (domain == "lock") service = e.state == "locked" ? "unlock" : "lock";
      else if (domain == "scene" || domain == "script") service = "turn_on";
      else if (domain == "automation") service = "trigger";
      else if (domain == "button" || domain == "input_button") service = "press";
      else if (domain == "media_player") service = "media_play_pause";
      else if (domain == "climate") {
        openDial(id);
        return;
      } else return;
      bool needsConfirm = isBarrier(e) && service != "lock" && service != "stop_cover";
      uint32_t now = plat::ms();
      if (needsConfirm && (confirmId_ != id || (int32_t)(confirmUntil_ - now) <= 0)) {
        confirmId_ = id;
        confirmUntil_ = now + kConfirmMs;
        break;
      }
      confirmId_.clear();
      send = true;
    }
  }
  buzz(send ? 40 : 15);
  if (send) {
    Lock l(m_.mutex);
    tapped_ = id;  // Wick reacts once Home Assistant says that it happened
    tappedAt_ = plat::ms();
    if (domain == "scene" || domain == "script" || domain == "automation" || domain == "button" || domain == "input_button")
      play(Clip::Magic);
  }
  if (send) ha_.callService(domain, service, id);
}

int Ui::rowAt(int y) const {
  int v = y - kListTop + scroll_;
  if (y < 64 || v < 0 || v % kRowStep > kRowH) return -1;
  return v / kRowStep;
}

void Ui::tap(int x, int y) {
  std::string entity, askId;
  bool send = false, cancel = false, allow = false, keep = false;
  int step = 0;
  {
    Lock l(m_.mutex);
    if (ringing()) return tapRinging(x, y);
    if (blocked()) return;
    dirty_ = true;
    if (playing() && shotBig_ && m_.talk == Talk::None) {  // a tap only closes the picture
      shotMs_ = 0;
      return;
    }
    if (alertAt_ && m_.talk == Talk::None) {
      if (plat::ms() - alertAt_ < 800) return;  // the finger was on its way to something else
      alertAt_ = 0;
      dirty_ = true;
      if (alert_ == Alert::Door) return;
      closeMenu();
      if (alert_ == Alert::Soon) return setPage(Calendar);
      person_ = -1;
      for (int i = 0; i < (int)m_.trackers.size(); i++)
        if (m_.trackers[i].id == alertId_) person_ = i;
      mapFitted_ = false;
      dialId_.clear();
      if (page_ != Map) openMap(page_);
      return;
    }
    int button = buttonAt(x, y);
    const Ask* ask = page_ == Agents ? currentAsk() : nullptr;
    if (m_.talk != Talk::None) {
      if (m_.talk == Talk::Review) send = button > 0, cancel = button < 0;
    } else if (ask) {
      // A question can appear under a finger that was on its way to something else.
      if (!button && ask->answer) return;
      if (abs(y - kButtonY - kButtonH / 2) > 42 || plat::ms() - askAt_ < 800) return;
      if (!ask->answer) hidden_.insert(ask->id);
      else askId = ask->id, allow = button > 0;
    } else if (page_ == Agents) {
      int nameY = m_.lines.empty() ? 196 : 112;
      if (abs(y - nameY - 12) < 34) step = x < C ? -1 : 1;
    } else if (wifiPage_ != WifiPage::Closed) {
      tapWifi(x, y);
    } else if (!dialId_.empty()) {
      dialId_.clear();
    } else if (page_ == Home) {
      if (pet.roomOpen()) pet.event(PetEvent::Tap, x, y);
      else if (y > 300 && y < 360) setPage(Controls);
      else if (y < 160 && currentAsk()) setPage(Agents);
      else if (onWick(x, y)) pet.event(PetEvent::Tap, x, y);
    } else if (page_ == Calendar) {
      if (calOpen_ < 0 && y < 76) {
        static constexpr int kChoices[] = {0, 5, 10, 15, 30};
        const int* i = std::find(std::begin(kChoices), std::end(kChoices), screen.remind);
        screen.remind = i >= std::end(kChoices) - 1 ? kChoices[0] : i[1];
        buzz(15);
        keep = true;
      } else {
        calOpen_ = calOpen_ >= 0 ? -1 : appointmentAt(y);
      }
    } else if (page_ == Countdown) {
      tapTimers(x, y, downAt_);
    } else if (page_ == Alarm) {
      tapAlarms(x, y);
    } else if (page_ == App) {
      keep = tapApp(x, y);
    } else if (page_ == Network) {
      tapNetwork(x, y);
    } else if (page_ == Nearby) {
      tapNearby(x, y);
    } else if (page_ == Timer) {
      if (button > 0) startStop(downAt_);
      else if (button < 0) lapOrReset(downAt_);
    } else if (page_ == Remote) {
      const PcState state = pc_.state();
      if (state == PcState::Connected && y < 92) pc_.pair(true);
      else if (state == PcState::Connected) remoteKey(remoteAt(x, y));
      else if (abs(y - kButtonY - kButtonH / 2) < 42 && state == PcState::Failed) restart();
      else if (abs(y - kButtonY - kButtonH / 2) < 42 && (state == PcState::Off || state == PcState::Starting)) setPage(Home);
      else if (abs(y - kButtonY - kButtonH / 2) < 42 && (state == PcState::Pairing || state == PcState::Looking)) pc_.pair(state != PcState::Pairing);
    } else if (page_ == Measure) {
      tapMeasure(x, y);
    } else if (page_ == Sharpen) {
      const int side = hypot(x - C + kStepX, y - kStepY) < 58 ? -1 : hypot(x - C - kStepX, y - kStepY) < 58 ? 1 : 0;
      if (side) changeKnifeAngle(side);
      else if (button > 0) zeroKnife();
      else if (button < 0) screen.knifeBuzz = !screen.knifeBuzz, buzz(25);
      keep = side || button;
    } else if (page_ == Controls) {
      int r = rowAt(y);
      if (r >= 0 && r < (int)m_.controls.size()) entity = m_.controls[r].id;
    } else if (page_ == Map) {
      if (hypot(x - C, y - kBackY) < 50) {
        leaveMap();
      } else if (abs(y - C) < 45 && (x < 75 || x > kScreen - 75)) {
        map_.zoomBy(x < C ? -1 : 1);
      } else if (y > 345) {
        nextPerson();
        fitMap();
      } else {
        for (int i = 0; i < (int)m_.trackers.size(); i++) {
          if (!m_.trackers[i].hasPosition) continue;
          int px, py;
          map_.project(m_.trackers[i].lat, m_.trackers[i].lon, px, py);
          if (hypot(px - x, py - 35 - y) < 38) person_ = i;
        }
      }
    }
  }
  if (!entity.empty()) tapEntity(entity);
  if (keep) screenChanged();
  if (send) sendHeard();
  if (cancel) cancelHeard();
  if (step) agents_.selectChat(step);
  if (!askId.empty()) {
    buzz(allow ? 40 : 15);
    agents_.answer(askId, allow);
    Lock l(m_.mutex);
    askId_.clear();
    shotHat_ = askId[0] == 'h' ? Hat::Hermes : Hat::None;
    play(allow ? Clip::Allow : Clip::Deny, true);
  }
}

void Ui::longPress(int x, int y) {
  Lock l(m_.mutex);
  if (ringing() || wifiPage_ != WifiPage::Closed) return;
  if (onWick(x, y) && !blocked() && !alertAt_ && !panel_ && m_.talk == Talk::None) {
    if (!pet.roomOpen()) buzz(25);
    pet.event(PetEvent::Hold, x, y);
    dirty_ = true;
    return;
  }
  if (const int key = page_ == Remote && !panel_ && pc_.state() == PcState::Connected ? remoteAt(x, y) : -1; key == kSofter || key == kLouder) {
    repeatKey_ = key;
    repeatAt_ = plat::ms();
    return;
  }
  if (page_ != Controls || !dialId_.empty() || blocked()) return;
  int r = rowAt(y);
  if (r >= 0 && r < (int)m_.controls.size() && openDial(m_.controls[r].id)) {
    buzz(25);
    dirty_ = true;
  }
}

int Ui::pullTop() const { return page_ == Map ? kPullTopMap : kPullTop; }

void Ui::scrollBy(float dy) {  // dy: how far the finger went down
  rest_ += dy;
  const int whole = (int)rest_;
  rest_ -= whole;
  if (page_ == Agents) chatScroll_ += whole;  // counts from the bottom
  else if (int* s = scroller()) *s = std::max(0, *s - whole);  // drawing knows where the list ends
  dirty_ = true;
}

void Ui::touch(bool down, int x, int y, uint32_t at) {
  if (covered()) {
    if (updating()) down_ = false;
    else if (down) coverTouch_ = true;
    else if (coverTouch_) coverTouch_ = false, uncover();
    return;
  }
  if (presenting_) return;
  if (typing() && !ringing()) return typeTouch(down, x, y);
  if (menu_ && !ringing() && !alertAt_ && !down_ && !blocked()) {
    Lock l(m_.mutex);
    return menuTouch(down, x, y);
  }
  if (sharpening() && !ringing() && !down_ && !panel_) return;  // wet fingers and drops of water. The buttons still work
  if (down && !down_) {
    Lock l(m_.mutex);
    // From the top edge on every page. The first page does not scroll, so there it can start anywhere.
    pulling_ = false;
    canPull_ = panel_ || (!ringing() && !blocked() && m_.talk == Talk::None && dialId_.empty() && wifiPage_ == WifiPage::Closed && (y < pullTop() || (page_ == Home && !pet.roomOpen())));
    canMenu_ = y > kMenuFrom && canOpenMenu();
    down_ = true;
    moved_ = held_ = across_ = false;
    caught_ = coastAt_ && fabsf(speed_) > 0.15f;
    coastAt_ = 0;
    speed_ = rest_ = 0;
    scroll0_ = scroller() ? *scroller() : 0;
    x0_ = lx_ = x;
    y0_ = ly_ = y;
    downAt_ = movedAt_ = at;
    if (!panel_ && !dialId_.empty() && hypotf(x - C, y - C) > 150) dialDragging_ = moved_ = true;
  }
  if (down) {
    Lock l(m_.mutex);
    if (dialDragging_ && !dialId_.empty()) {
      float a = atan2f(y - C, x - C) * 180 / (float)M_PI;  // 0 = right, clockwise
      float rel = fmodf(a - 135 + 720, 360);
      if (rel > 270) rel = rel > 315 ? 0 : 270;            // the gap at the bottom
      float v = dialMin_ + rel / 270 * (dialMax_ - dialMin_);
      dialValue_ = roundf(v / dialStep_) * dialStep_;
      dirty_ = true;
      return;
    }
    const int dx = x - x0_, dy = y - y0_;
    if (!moved_ && !timerTurning_ && hypotf(dx, dy) > kDragStart && !ringing() && !blocked() && m_.talk == Talk::None && turnsTimer(dx, dy)) {
      timerTurning_ = moved_ = true;
      timerAngle_ = atan2f(y0_ - C, x0_ - C) * 180 / (float)M_PI;
      timerRest_ = 0;
    }
    if (timerTurning_) return turnTimer(x, y);
    if (!moved_ && !held_ && hypotf(dx, dy) > kDragStart) {
      moved_ = true;
      across_ = abs(dx) > abs(dy);  // stays like this, so a swipe in a bow does not scroll and the other way around
      pulling_ = canPull_ && !across_ && (panel_ ? dy < 0 : dy > 0);
      if (panel_ && across_ && panelOpen_ == 1 && y0_ >= kSetTop && y0_ < kSetTop + kSliders * kSetStep) sliding_ = (y0_ - kSetTop) / kSetStep;
      if (pulling_ && !panel_) panelFocus_ = -1;
      canMenu_ = canMenu_ && !across_ && dy < 0;
    }
    if (moved_ && canMenu_) {  // up from the bottom edge
      if (dy > -kMenuPull) return;
      down_ = canMenu_ = false;
      note("menu");
      buzz(15);
      openMenu();
      return;
    }
    if (moved_ && !pulling_ && !panel_ && wifiPage_ == WifiPage::Closed && !blocked() && !alertAt_ && m_.talk == Talk::None && onWick(x0_, y0_)) pet.event(PetEvent::Stroke, x, y);
    if (sliding_ >= 0) slide(sliding_, x);
    if (pulling_) {
      panelOpen_ = std::clamp((panel_ ? 1.0f : 0.0f) + dy / 300.0f, 0.0f, 1.0f);
      dirty_ = true;
    } else if (moved_ && !held_ && !panel_ && !blocked() && dialId_.empty()) {
      if (page_ == Map && x0_ > 36 && x0_ < kScreen - 36) map_.pan(x - lx_, y - ly_), dirty_ = true;
      else if (page_ != Map && !across_) scrollBy(y - ly_);
    }
    if (const uint32_t dt = at - movedAt_; dt > 0) {
      speed_ += ((y - ly_) / (float)dt - speed_) * std::min(1.0f, dt / 40.0f);
      movedAt_ = at;
    }
    lx_ = x, ly_ = y;
    return;
  }
  if (!down_) return;
  down_ = false;
  if (timerTurning_) {
    timerTurning_ = false;
    note("turn");
    return buzz(15);
  }
  const int dx = lx_ - x0_, dy = ly_ - y0_;
  int slid;
  bool wasDial, tapped = !moved_ && !held_ && !caught_;
  int row = -1;
  {
    Lock l(m_.mutex);
    wasDial = dialDragging_ && !dialId_.empty();
    dialDragging_ = false;
    slid = sliding_;
    sliding_ = -1;
    if (moved_ && !held_ && !wasDial && !pulling_ && !caught_ && at - downAt_ < kTapMs && hypotf(dx, dy) < kTapSlack) {
      tapped = true;
      if (scroller()) *scroller() = scroll0_;
    }
    if (pulling_ || panel_) {
      if (pulling_) {  // far enough, or a quick flick
        const bool flick = at - downAt_ < 250 && abs(dy) > kSwipe;
        panel_ = panel_ ? dy > -60 && !flick : dy > 60 || flick;
        note(panel_ ? "panel" : "nopanel");
      } else if (slid < 0 && tapped && y0_ >= kSetTop && (y0_ - kSetTop) % kSetStep < kSetH) {
        row = (y0_ - kSetTop) / kSetStep;
      }
      pulling_ = false;
      dirty_ = true;
      tapped = false;
      if (row >= kSetRows) row = -1;
      if (row == kSetWifi && x0_ > C) row = kSetMoves;
      if (row >= 0 && row < kSliders) slide(slid = row, x0_);
      if (row < 0 && slid < 0) return;
    }
  }
  if (slid >= 0) {
    note(slid ? "volume" : "level");
    if (slid) voice_.sample();  // that is answer enough
    else buzz(15);
    screenChanged();
  } else if (row >= 0) {
    note("switch");
    flip(row);
  } else if (wasDial) {
    note("dial");
    sendDial();
    buzz(20);
  } else if (tapped && canMenu_ && y0_ > kDotsFrom) {
    note("menu");
    Lock l(m_.mutex);
    openMenu();
    menuSkip_ = false;  // that finger is gone
  } else if (tapped) {
    note("tap");
    tap(x0_, y0_);
  } else if (moved_ && !held_) {
    Lock l(m_.mutex);
    if (page_ == Map && x0_ > 36 && x0_ < kScreen - 36) return note("pan");
    if (ringing() || blocked() || m_.talk != Talk::None) {
      note("ignored");
    } else if (pet.stroking() && page_ == Home) {
      note("stroke");
    } else if (across_ && abs(dx) >= kSwipe && alertAt_) {
      alertAt_ = 0, dirty_ = true;
    } else if (across_ && abs(dx) >= kSwipe) {
      note(dx < 0 ? "swipeleft" : "swiperight");
      if (wifiPage_ != WifiPage::Closed) wifiBack();
      else if (!dialId_.empty()) dialId_.clear(), dirty_ = true;
      else if (calOpen_ >= 0) calOpen_ = -1, dirty_ = true;
      else if (page_ == Countdown && closesToList()) closeTimer();
      else if (page_ == Alarm && closesToAlarms()) closeAlarm();
      else if (page_ == Nearby && dx > 0 && nearBack()) {}
      else if (page_ == Network && dx > 0 && networkBack()) {}
      else stepPage(dx < 0 ? 1 : -1);
    } else if (!across_ && dialId_.empty()) {
      note("scroll");
      if (at - movedAt_ < 60 && fabsf(speed_) > 0.2f) coastAt_ = plat::ms(), coastPos_ = INT_MIN;
    } else {
      note("tooshort");
    }
  }
}
