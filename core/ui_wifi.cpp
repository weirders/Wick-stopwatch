// The page for other Wi-Fi networks, opened from the settings: what is in range, and a keyboard for the password.
#include <math.h>

#include <algorithm>

#include "fonts_data.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static constexpr int kTop = 118, kRow = 66, kBottom = kScreen - 34;
static constexpr uint32_t kFreshMs = 1000, kEraseAfterMs = 500, kEraseEveryMs = 90, kShowMs = 1500;
static constexpr size_t kShortest = 8, kLongest = 63;  // what WPA2 allows
static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

// ---- Opening, closing and what goes on -------------------------------------------------------

void Ui::openWifi() {
  if (page_ != Home) setPage(Home);  // the pages for the PC and for looking around switch Wi-Fi off
  panel_ = false;
  panelOpen_ = 0;
  wifiPage_ = WifiPage::List;
  wifiScroll_ = 0;
  wifi_.watch(true);
  wifiNets_ = wifi_.nets();
  wifiAt_ = plat::ms();
  dirty_ = true;
}

void Ui::closeWifi() {
  if (wifiPage_ == WifiPage::Closed) return;
  wifiPage_ = WifiPage::Closed;
  std::fill(typed_.begin(), typed_.end(), 0);  // the password does not stay in memory here
  typed_.clear();
  wifi_.watch(false);
  dirty_ = true;
}

void Ui::wifiBack() {
  dirty_ = true;
  if (wifiPage_ == WifiPage::List) return closeWifi();
  wifiPage_ = WifiPage::List;
  std::fill(typed_.begin(), typed_.end(), 0);
  typed_.clear();
}

void Ui::joinWifi() {
  if (wifiPage_ == WifiPage::Type && typed_.size() < kShortest) return;
  wifi_.join(wifiNet_.name, typed_);
  wifiPage_ = WifiPage::Wait;
  wifiWas_ = JoinState::Joining;
  buzz(30);
  dirty_ = true;
}

void Ui::watchWifi() {
  if (wifiPage_ == WifiPage::Closed) return;
  if (blocked() || m_.talk != Talk::None) return closeWifi();
  const uint32_t now = plat::ms();
  if (wifiPage_ == WifiPage::Type) {
    if (keyDown_ == kErase && now - keyAt_ > kEraseAfterMs && !typed_.empty()) {
      keyAt_ = now - kEraseAfterMs + kEraseEveryMs;
      typed_.pop_back();
      dirty_ = true;
    }
    if (typedAt_ && now - typedAt_ > kShowMs) typedAt_ = 0, dirty_ = true;
    return;
  }
  if (wifiPage_ == WifiPage::Wait) {
    const JoinState s = wifi_.state();
    if (s != wifiWas_) {
      wifiWas_ = s;
      dirty_ = true;
      if (s == JoinState::Joined) {
        buzz(40);
        std::fill(typed_.begin(), typed_.end(), 0);
        typed_.clear();
      } else if (s != JoinState::Joining) {
        buzz(120);
      }
    }
    return;
  }
  if (now - wifiAt_ >= kFreshMs && !down_ && !coastAt_) {
    wifiAt_ = now;
    wifiNets_ = wifi_.nets();
    dirty_ = true;
  }
}

// ---- The list --------------------------------------------------------------------------------

static const char* about(const WifiNet& n) {
  if (n.joined) return "Connected";
  if (n.known) return n.rssi == -127 ? "Saved, not in range" : "Saved";
  return n.lock == WifiNet::Company ? "Company login, not possible" : n.lock == WifiNet::Open ? "No password" : "Password needed";
}

void Ui::drawWifi() {
  switch (wifiPage_) {
    case WifiPage::Type: return drawKeyboard();
    case WifiPage::Wait: return drawWifiWait();
    case WifiPage::Net: {
      drawBack();
      drawWick(C, 140, 130);
      text(wifiNet_.name, C, 232, 380, Medium, theme::text);
      text(about(wifiNet_), C, 264, 380, Small, theme::dim);
      if (wifiNet_.home) text("From settings.toml", C, 292, 380, Small, theme::faint);
      if (wifiNet_.home && wifiNet_.joined) return;
      if (wifiNet_.home) return drawButtons("Join", nullptr, 0);
      if (wifiNet_.joined) return drawButtons("Forget", nullptr, 0);
      return drawButtons("Forget", "Join", theme::accent);
    }
    default: break;
  }
  wifiScroll_ = std::clamp(wifiScroll_, 0, std::max(0, (int)wifiNets_.size() * kRow + 50 - (kBottom - kTop)));
  c_.setClipRect(0, kTop, kScreen, kBottom - kTop);
  for (int i = 0; i < (int)wifiNets_.size(); i++) {
    const int mid = kTop + 6 + i * kRow - wifiScroll_ + kRow / 2;
    if (mid > kBottom + kRow || mid < kTop - kRow) continue;
    const WifiNet& n = wifiNets_[i];
    const bool off = n.rssi == -127 && !n.joined, no = n.lock == WifiNet::Company && !n.known;
    const float strong = n.rssi == -127 ? n.joined ? 1 : 0 : std::clamp((n.rssi + 95) / 45.0f, 0.1f, 1.0f);
    for (int b = 0; b < 4; b++)
      c_.fillRect(C - 178 + b * 8, mid + 12 - (b + 1) * 6, 6, (b + 1) * 6, rgb(strong * 4 > b + 0.3f ? (n.joined ? theme::accent : theme::people[0]) : theme::line));
    text(n.name, C - 134, mid - 13, 290, Medium, off || no ? theme::dim : theme::text, middle_left);
    text(about(n), C - 134, mid + 14, 290, Small, n.joined ? theme::accent : theme::dim, middle_left);
  }
  c_.clearClipRect();
  drawBack();
  text(wifiNets_.size() < 2 ? "Wi-Fi, looking around" : "Wi-Fi", C, 94, 300, Small, theme::dim);
}

void Ui::drawWifiWait() {
  const JoinState s = wifi_.state();
  drawWick(C, 140, 170);
  const bool busy = s == JoinState::Joining || s == JoinState::Looking;
  text(busy ? "Connecting" : s == JoinState::Joined ? "Connected" : s == JoinState::WrongPassword ? "That password does not fit" : s == JoinState::NotFound ? "It is gone" : "It did not work", C, 250, 400,
       Medium, s == JoinState::Joined || busy ? theme::text : theme::warn);
  text(wifiNet_.name, C, 284, 380, Small, theme::dim);
  if (s == JoinState::Joined) text("I will remember it", C, 312, 380, Small, theme::faint);
  if (s == JoinState::NotFound) text("A hotspot has to be on, at 2.4 GHz", C, 312, 400, Small, theme::faint);
  if (busy) drawButtons("Back", nullptr, 0);
  else if (s == JoinState::Joined) drawButtons("Done", nullptr, 0);
  else drawButtons("Back", s == JoinState::WrongPassword ? "Change" : "Again", theme::accent);
}

void Ui::typePassword(bool keep) {
  if (!keep) typed_.clear();
  typed_.reserve(kLongest + 1);  // so no copies of it stay behind
  wifiPage_ = WifiPage::Type;
  keys_ = Keys::Small;
  keyDown_ = 0;
  dirty_ = true;
}

void Ui::tapWifi(int x, int y) {
  const int button = buttonAt(x, y);
  const bool lone = abs(y - 370) < 42 && abs(x - C) < 80;  // the only button stands in the middle
  dirty_ = true;
  if (wifiPage_ == WifiPage::Wait) {
    const JoinState s = wifi_.state();
    if (s == JoinState::Joining || s == JoinState::Looking) {
      if (lone) wifiBack();
    } else if (s == JoinState::Joined) {
      if (lone) closeWifi();
    } else if (button < 0) {
      wifiBack();
    } else if (button > 0) {
      if (s == JoinState::WrongPassword) typePassword(true);
      else joinWifi();
    }
    return;
  }
  if (hypot(x - C, y - 42) < 50) return wifiBack();
  if (wifiPage_ == WifiPage::Net) {
    if (wifiNet_.home ? lone && !wifiNet_.joined : button > 0 && !wifiNet_.joined) {
      joinWifi();
    } else if (!wifiNet_.home && (wifiNet_.joined ? lone : button < 0)) {
      wifi_.forget(wifiNet_.name);
      buzz(30);
      wifiNets_ = wifi_.nets();
      wifiBack();
    }
    return;
  }
  const int v = y - kTop - 6 + wifiScroll_;
  if (y < kTop || v < 0 || v / kRow >= (int)wifiNets_.size()) return;
  wifiNet_ = wifiNets_[v / kRow];
  buzz(15);
  if (wifiNet_.known) wifiPage_ = WifiPage::Net;
  else if (wifiNet_.lock == WifiNet::Open) joinWifi();
  else if (wifiNet_.lock == WifiNet::Password) typePassword(false);
}

// ---- The keyboard ----------------------------------------------------------------------------
// Small keys on a small round glass. So the key under the finger shows large above it, sliding goes to another one, and it only
// counts when the finger goes up.

struct Key { int16_t x, y, w; char c; };
static constexpr int kKeyH = 52;

static std::vector<Key> keysOf(int set) {
  static const char* const rows[4][4] = {{"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"},
                                         {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"},
                                         {"1234567890", "!@#$%^&*()", "-_=+/:;\"'", ".,?~|<>"},
                                         {"1234567890", "[]{}\\`", "", ""}};
  static constexpr int ys[] = {122, 176, 230, 284}, steps[] = {38, 43, 43, 43};
  std::vector<Key> out;
  for (int r = 0; r < 4; r++) {
    const int n = strlen(rows[set][r]);
    for (int i = 0; i < n; i++) out.push_back({(int16_t)(C + (2 * i - n + 1) * steps[r] / 2), (int16_t)ys[r], (int16_t)(steps[r] - 4), rows[set][r][i]});
  }
  out.push_back({C - 182, 284, 54, Ui::kShift});
  out.push_back({C + 182, 284, 54, Ui::kErase});
  out.push_back({C - 125, 338, 82, Ui::kSwap});
  out.push_back({C - 5, 338, 146, ' '});
  out.push_back({C + 121, 338, 94, Ui::kJoin});
  out.push_back({C, 402, 96, Ui::kBack});
  return out;
}

static char keyAt(int set, int x, int y) {
  char best = 0;
  float least = 46;
  for (auto& k : keysOf(set)) {
    const float dx = std::max(0.0f, abs(x - k.x) - k.w / 2.0f), dy = std::max(0.0f, abs(y - k.y) - kKeyH / 2.0f);
    const float d = hypotf(dx, dy);
    if (d < least) least = d, best = k.c;
  }
  return best;
}

std::pair<int, int> Ui::keyPlace(char c) const {
  for (auto& k : keysOf((int)keys_))
    if (k.c == c) return {k.x, k.y};
  return {-1, -1};
}

void Ui::typeTouch(bool down, int x, int y) {
  Lock l(m_.mutex);
  if (down) {
    const char k = keyAt((int)keys_, x, y);
    if (!down_ || (k != keyDown_ && keyDown_ != kErase)) {  // erasing goes on until the finger goes up
      if (!down_ || k) keyDown_ = k;
      keyAt_ = plat::ms();
      dirty_ = true;
      if (!down_ && k == kErase && !typed_.empty()) typed_.pop_back();
    }
    down_ = true;
    return;
  }
  if (!down_) return;
  down_ = moved_ = held_ = false;
  dirty_ = true;
  const char k = std::exchange(keyDown_, 0);
  switch (k) {
    case 0: case kErase: return;
    case kShift:
      keys_ = keys_ == Keys::Small ? Keys::Large : keys_ == Keys::Large ? Keys::Small : keys_ == Keys::Signs ? Keys::More : Keys::Signs;
      keysStay_ = keys_ == Keys::Large && plat::ms() - shiftAt_ < 500;
      if (plat::ms() - shiftAt_ < 500 && keys_ == Keys::Small) keys_ = Keys::Large, keysStay_ = true;  // twice: they stay large
      shiftAt_ = plat::ms();
      return;
    case kSwap: keys_ = keys_ == Keys::Small || keys_ == Keys::Large ? Keys::Signs : Keys::Small; return;
    case kJoin: return joinWifi();
    case kBack: return wifiBack();
  }
  if (typed_.size() >= kLongest) return buzz(60);
  typed_ += k;
  typedAt_ = plat::ms();
  if (keys_ == Keys::Large && !keysStay_) keys_ = Keys::Small;
  buzz(8);
}

void Ui::drawKeyboard() {
  text(wifiNet_.name, C, 32, 210, Small, theme::dim);
  if (typed_.empty()) {
    text("Password", C, 70, 280, Medium, theme::faint);
  } else {  // the end of it, as it is typed: this small, you have to see what you do
    font(Medium, theme::text);
    size_t from = 0;
    while (from < typed_.size() && c_.textWidth(typed_.c_str() + from) > 270) from++;
    const int w = c_.textWidth(typed_.c_str() + from), x = C - w / 2;
    c_.setTextDatum(middle_left);
    c_.drawString(typed_.c_str() + from, x, 70);
    c_.fillRect(x + w + 3, 58, 2, 24, rgb(theme::accent));
  }
  const bool ready = typed_.size() >= kShortest, signs = keys_ == Keys::Signs || keys_ == Keys::More;
  const Key* shown = nullptr;
  const auto keys = keysOf((int)keys_);
  for (auto& k : keys) {
    const bool on = k.c == keyDown_;
    const uint32_t back = k.c == kJoin && ready ? theme::accent : on ? theme::line : (k.c == kShift && keys_ == Keys::Large) ? theme::cardOn : theme::card;
    c_.fillSmoothRoundRect(k.x - k.w / 2, k.y - kKeyH / 2 + 2, k.w, kKeyH - 4, 10, rgb(back));
    const uint32_t ink = k.c == kJoin ? ready ? theme::bg : theme::faint : theme::text;
    switch (k.c) {
      case kShift:
        if (signs) {
          text(keys_ == Keys::Signs ? "[ ]" : "!?", k.x, k.y, 50, Small, ink);
        } else {
          c_.fillTriangle(k.x - 12, k.y + 1, k.x + 12, k.y + 1, k.x, k.y - 13, rgb(keys_ == Keys::Large ? theme::accent : ink));
          c_.fillRect(k.x - 5, k.y + 1, 11, 9, rgb(keys_ == Keys::Large ? theme::accent : ink));
          if (keysStay_ && keys_ == Keys::Large) c_.fillRect(k.x - 8, k.y + 14, 17, 3, rgb(theme::accent));
        }
        break;
      case kErase:
        c_.fillTriangle(k.x - 17, k.y, k.x - 7, k.y - 11, k.x - 7, k.y + 11, rgb(ink));
        c_.fillRect(k.x - 7, k.y - 11, 24, 23, rgb(ink));
        c_.drawWideLine(k.x, k.y - 5, k.x + 10, k.y + 5, 1.5f, rgb(back));
        c_.drawWideLine(k.x, k.y + 5, k.x + 10, k.y - 5, 1.5f, rgb(back));
        break;
      case kSwap: text(signs ? "abc" : "#+=", k.x, k.y, 76, Small, ink); break;
      case kJoin: text("Join", k.x, k.y, 86, Medium, ink); break;
      case kBack: text("Back", k.x, k.y, 90, Small, theme::dim); break;
      case ' ': text("space", k.x, k.y, 140, Small, theme::faint); break;
      default: text(std::string(1, k.c), k.x, k.y, 40, Medium, ink); if (on) shown = &k;
    }
  }
  if (shown) {
    const int x = std::clamp<int>(shown->x, C - 150, C + 150), y = shown->y - 74;
    c_.fillSmoothCircle(x, y, 38, rgb(theme::accent));
    font(Medium, theme::bg);
    c_.setTextDatum(middle_center);
    c_.setTextSize(1.8f);  // the large font only has numbers
    c_.drawString(std::string(1, shown->c).c_str(), x, y);
    c_.setTextSize(1);
  }
}
