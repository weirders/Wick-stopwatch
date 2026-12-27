// The page for the network that the watch is on: which devices are there, which have a web page, and what one answers on.
#include <math.h>
#include <string.h>

#include <algorithm>

#include "fonts_data.h"
#include "identify.h"
#include "monsters.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static constexpr int kTop = 74, kRow = 66, kHead = 66, kBottom = 392;
static constexpr int kDetailTop = 74, kDetailBottom = 392;
static constexpr int kPillY = 398, kPillH = 46, kPillW = 176;
static constexpr int kStartY = 330, kStartH = 60;
static constexpr int kQr = 132;
static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

static bool madeUp(const NetHost& h) { return h.mac[0] & 2; }  // phones and laptops choose an address of their own for each network
static std::string makerText(const NetHost& h) { return madeUp(h) ? "" : makerOf(h.mac); }
static std::string titleOf(const NetHost& h) {
  if (h.self) return "This watch";
  if (!h.name.empty()) return h.name;
  if (h.router) return "Your router";
  for (auto& w : h.web)
    if (!w.title.empty()) return w.title;
  const std::string m = makerText(h);
  return !m.empty() ? m : madeUp(h) ? "Phone or laptop" : ipText(h.ip);
}
static Found foundOf(const NetHost& h) {
  Found f;
  f.kind = Spot::Station, f.lasting = !madeUp(h);
  memcpy(f.mac, h.mac, 6);
  snprintf(f.name, sizeof f.name, "%s", h.name.c_str());
  addMaker(f);
  return f;
}

void Ui::startNetwork() {
  if (wifi_.current().empty()) {
    toast_ = "No Wi-Fi yet, one moment", toastUntil_ = plat::ms() + 3000;
  } else if (!net_.busy()) {
    netOpen_ = 0, netScroll_ = 0;
    net_.start();
    buzz(25);
  }
  dirty_ = true;
}

bool Ui::networkBack() {
  if (!netOpen_) return false;
  netOpen_ = 0;
  return dirty_ = true;
}

bool Ui::networkEmpty() const { return !netOpen_ && netHosts_.empty(); }

void Ui::watchNetwork() {
  if (page_ != Network) return;
  const uint32_t now = plat::ms();
  if (net_.version() != netSeen_ && now - netAt_ > 250 && !down_ && !coastAt_) {
    netSeen_ = net_.version(), netAt_ = now;
    netHosts_ = net_.hosts();
    dirty_ = true;
  } else if (net_.busy() && now - netAt_ > 500) {
    netAt_ = now, dirty_ = true;  // how far it is
  }
}

void Ui::drawPill(const std::string& s, uint32_t color, float part) {
  c_.fillSmoothRoundRect(C - kPillW / 2, kPillY, kPillW, kPillH, kPillH / 2, rgb(theme::card));
  if (part > 0) c_.fillSmoothRoundRect(C - kPillW / 2 + 24, kPillY + kPillH - 8, std::max(6, (int)((kPillW - 48) * part)), 4, 2, rgb(theme::accent));
  text(s, C, kPillY + kPillH / 2 - (part > 0 ? 3 : 0), kPillW - 20, Small, color);
}

void Ui::drawNetwork() {
  if (netOpen_) return drawNetHost();
  if (netHosts_.empty()) {
    const bool lost = net_.step() == NetScan::Step::NoNetwork;
    drawClip(c_, C, 128, 180, net_.busy() ? Clip::Searching : Clip::Safari, plat::ms());
    text(net_.busy() ? "Looking around" : lost ? "No network" : "Who is on my Wi-Fi?", C, 246, 400, Medium, lost ? theme::warn : theme::text);
    const std::string on = wifi_.current();
    text(on.empty() ? "Waiting for Wi-Fi" : on, C, 282, 380, Small, theme::dim);
    if (!net_.busy()) {
      c_.fillSmoothRoundRect(C - 84, kStartY, 168, kStartH, kStartH / 2, rgb(on.empty() ? theme::card : theme::accent));
      text("Scan", C, kStartY + kStartH / 2, 150, Medium, on.empty() ? theme::dim : theme::bg);
    }
    return drawDots();
  }
  const int n = netHosts_.size();
  netScroll_ = std::clamp(netScroll_, 0, std::max(0, kHead + n * kRow + 10 - (kBottom - kTop)));
  c_.setClipRect(0, kTop, kScreen, kBottom - kTop);
  const int percent = (int)(net_.progress() * 100);
  const int web = std::count_if(netHosts_.begin(), netHosts_.end(), [](const NetHost& h) { return !h.web.empty(); });
  text(std::to_string(n) + (n == 1 ? " device" : " devices"), C, kTop + 18 - netScroll_, 380, Medium, theme::text);
  const bool looking = net_.busy() && !net_.portsOf();
  text(looking && net_.step() == NetScan::Step::Devices ? "Looking for more, " + std::to_string(percent) + "%"
       : looking ? "Asking for web pages, " + std::to_string(percent) + "%" : std::to_string(web) + " with a web page",
       C, kTop + 46 - netScroll_, 360, Small, looking ? theme::accent : theme::dim);
  for (int i = 0; i < n; i++) {
    const int y = kTop + kHead + i * kRow - netScroll_, mid = y + kRow / 2;
    if (y > kBottom || y + kRow < kTop) continue;
    const NetHost& h = netHosts_[i];
    text(h.self ? ICON_WATCH : h.web.empty() ? ICON_LAN : ICON_WEB, C - 164, mid, 60, Icon, h.web.empty() ? theme::faint : theme::accent);
    const std::string title = titleOf(h), maker = makerText(h);
    text(title, C - 134, mid - 13, 300, Medium, theme::text, middle_left);
    std::string line = ipText(h.ip);
    if (h.router && title != "Your router") line += ", router";
    else if (!maker.empty() && maker != title) line += ", " + maker;
    text(line, C - 134, mid + 14, 290, Small, theme::dim, middle_left);
  }
  c_.clearClipRect();
  if (!net_.busy()) drawPill("Scan again", theme::accent, 0);
  else drawPill("Stop", theme::text, 0);
}

void Ui::drawNetHost() {
  NetHost h;
  if (!net_.host(netOpen_, h)) {
    netOpen_ = 0;
    return drawNetwork();
  }
  struct Line { std::string s; FontId f; uint32_t color; int y; };
  std::vector<Line> lines;
  const Found f = foundOf(h);
  const int m = h.self ? -1 : h.router ? 0 : monsterOf(f, 0), room = m < 0 ? 0 : 116;
  int y = room;
  auto put = [&](const std::string& s, int width, FontId f, uint32_t color, int height) {
    font(f, color);
    for (auto& l : wrap(s, width)) lines.push_back({l, f, color, y += height});
  };
  auto fact = [&](const char* what, const std::string& says) {
    if (says.empty()) return;
    y += 12;
    put(what, 340, Small, theme::faint, 24);
    put(says, 360, Small, theme::text, 26);
  };
  put(titleOf(h), 300, Medium, h.web.empty() ? theme::text : theme::accent, 32);
  fact("Address", ipText(h.ip));
  if (h.router) fact("Role", "The router: everything goes through it");
  int qrAt = 0;
  if (!h.web.empty()) {
    for (size_t i = 0; i < h.web.size(); i++) {
      const WebPage& w = h.web[i];
      fact(i ? "And" : h.web.size() > 1 ? "Web pages" : "Web page", pageAddress(h, w));
      if (!w.title.empty()) put(w.title, 340, Small, theme::dim, 26);
      if (w.secure) put("Secure, I did not look inside", 340, Small, theme::dim, 26);
      else if (w.code == 401 || w.code == 403) put("Asks for a password", 340, Small, theme::dim, 26);
      if (!w.server.empty()) put("Runs " + w.server, 340, Small, theme::dim, 26);
    }
    qrAt = y + 26;
    y = qrAt + kQr + 8;
    put("Scan it with your phone", 340, Small, theme::faint, 22);
  } else if (!h.self) {
    fact("Web page", h.looked ? "None found" : "Not looked at yet");
  }
  const std::string maker = makerText(h);
  fact("Maker", !maker.empty() ? maker : madeUp(h) && !h.self ? "Hidden: it made up its address, as phones do" : "");
  if (!madeUp(h)) fact("Known for", knownFor(f));
  char b[20];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", h.mac[0], h.mac[1], h.mac[2], h.mac[3], h.mac[4], h.mac[5]);
  fact("Hardware address", b);
  if (!h.self) {
    const bool here = net_.portsOf() == h.ip;
    if (h.open.empty()) {
      if (h.scanned != NetHost::Ports::None) fact("Open ports", h.scanned == NetHost::Ports::All ? "None at all" : "None of the usual ones");
      else if (here) fact("Open ports", "Nothing yet");
    } else {
      y += 12;
      put(h.scanned == NetHost::Ports::All ? "Open ports, of all 65,535" : h.scanned == NetHost::Ports::Usual ? "Open ports, of the usual ones" : "Open ports so far", 340, Small, theme::faint, 24);
      for (int p : h.open) {
        const char* name = portName(p);
        put(std::to_string(p) + (*name ? std::string("  ") + name : ""), 360, Small, p == 23 || p == 2375 || p == 5555 ? theme::warn : theme::text, 26);
      }
    }
  }
  netDetailScroll_ = std::clamp(netDetailScroll_, 0, std::max(0, y + 40 - (kDetailBottom - kDetailTop)));
  c_.setClipRect(0, kDetailTop, kScreen, kDetailBottom - kDetailTop);
  if (m >= 0 && netDetailScroll_ < room) drawClip(c_, C, kDetailTop + 58 - netDetailScroll_, 108, kMonsters[m].clip, 400);
  for (auto& l : lines)
    if (const int at = kDetailTop + l.y - netDetailScroll_; at > kDetailTop - 20 && at < kDetailBottom + 20) text(l.s, C, at, 390, l.f, l.color);
  if (const int at = kDetailTop + qrAt - netDetailScroll_; qrAt && at > kDetailTop - kQr && at < kDetailBottom) {
    c_.fillRect(C - kQr / 2 - 8, at - 8, kQr + 16, kQr + 16, TFT_WHITE);
    c_.qrcode(pageAddress(h, h.web[0]).c_str(), C - kQr / 2, at, kQr, 3);
  }
  c_.clearClipRect();
  drawBack();
  if (h.self) return;
  if (net_.portsOf() == h.ip) drawPill("Stop, " + std::to_string((int)(net_.progress() * 100)) + "%", theme::text, net_.progress());
  else if (net_.busy()) drawPill("Still looking around", theme::faint, 0);
  else drawPill(h.scanned == NetHost::Ports::None ? "Scan ports" : h.scanned == NetHost::Ports::Usual ? "Scan all ports" : "Scan again", theme::accent, 0);
}

void Ui::networkMain() {
  dirty_ = true;
  if (!netOpen_) {
    if (net_.busy()) net_.stop(), buzz(25);
    else startNetwork();
    return;
  }
  NetHost h;
  if (!net_.host(netOpen_, h) || h.self) return;
  if (net_.portsOf() == h.ip) {
    net_.stop();
  } else if (!net_.busy() && !wifi_.current().empty()) {
    net_.scanPorts(h.ip, h.scanned != NetHost::Ports::None);
  } else {
    return;
  }
  buzz(25);
}

void Ui::tapNetwork(int x, int y) {
  if (netOpen_ && hypot(x - C, y - 42) < 50) return void(networkBack());
  if (networkEmpty()) {
    if (y > kStartY - 10 && y < kStartY + kStartH + 10 && abs(x - C) < 100 && !net_.busy()) startNetwork();
    return;
  }
  if (y > kPillY - 8 && abs(x - C) < kPillW / 2 + 10) return networkMain();
  if (netOpen_) return;
  const int v = y - kTop - kHead + netScroll_;
  if (y < kTop || v < 0 || v / kRow >= (int)netHosts_.size()) return;
  netOpen_ = netHosts_[v / kRow].ip;
  netDetailScroll_ = 0;
  buzz(15);
  dirty_ = true;
}
