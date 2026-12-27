// The menu: all pages as a ring of icons. There you also hide the ones you do not use, and put them in another order.
#include <math.h>

#include <algorithm>

#include "fonts_data.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static constexpr int kRingR = 180, kIconR = 33;
static constexpr int kPillY = 288, kPillW = 116, kPillH = 50;
static constexpr int kDragFrom = 18;
static constexpr uint32_t kGrowMs = 160, kHoldMs = 550;

// In the order of the pages in ui.h.
static const struct { const char *icon, *name; } kPages[] = {
    {ICON_CLOCK_OUTLINE, "Clock"},      {ICON_HOME, "Home"},          {ICON_CHAT_PROCESSING, "Agents"},
    {ICON_PRESENTATION_PLAY, "PC remote"}, {ICON_CALENDAR, "Calendar"}, {ICON_KNIFE, "Knife angle"},
    {ICON_SPIRIT_LEVEL, "Level"},       {ICON_RADAR, "Nearby"},       {ICON_LAN, "Network"},
    {ICON_TIMER_SAND, "Timers"},        {ICON_TIMER_OUTLINE, "Stopwatch"}, {ICON_ALARM, "Alarm"}, {ICON_CELLPHONE_LINK, "Web app"},
    {ICON_MAP_MARKER, "Map"}};

static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

static int pageOf(char id) { return std::string(Ui::kPageIds).find(id); }

int Ui::pageAfter(int page, int step) const { return pageOf(row.step(kPageIds[page], step)); }

bool Ui::canOpenMenu() const {
  return !menu_ && !panel_ && !presenting_ && !ringing() && !blocked() && !alertAt_ && m_.talk == Talk::None && dialId_.empty() &&
         wifiPage_ == WifiPage::Closed && !pet.roomOpen() && !sharpening();
}

void Ui::openMenu() {
  menu_ = true;
  menuEdit_ = menuDown_ = false;
  menuSkip_ = true;
  menuDrag_ = -1;
  menuAt_ = plat::ms();
  menuFocus_ = page_ == Map ? row.size() : row.find(kPageIds[page_]);
  dirty_ = true;
}

void Ui::closeMenu() {
  if (!menu_) return;
  menu_ = false;
  menuDrag_ = -1;
  dirty_ = true;
}

// The icon there, -1 for none. The map stands behind the others.
int Ui::menuAt(int x, int y) const {
  const float r = hypotf(x - C, y - C);
  if (r < kRingR - 56) return -1;
  const int n = row.size() + 1;
  const float turn = (atan2f(y - C, x - C) + (float)M_PI / 2) / (2 * (float)M_PI);
  return ((int)lroundf(turn * n) % n + n) % n;
}

void Ui::drawMenu() {
  const uint32_t age = plat::ms() - menuAt_;
  const float grown = std::min(1.0f, (age + 40) / (float)kGrowMs);
  if (grown < 1) dirty_ = true;
  const int n = row.size() + 1;
  auto draw = [&](int i, int x, int y, int r) {
    const bool map = i == n - 1, hidden = !map && row.hidden(i);
    const int p = map ? (int)Map : pageOf(row.at(i));
    const bool here = p == page_ && !menuEdit_;
    if (i == menuFocus_) c_.fillSmoothCircle(x, y, r + 3, rgb(theme::text));
    c_.fillSmoothCircle(x, y, r, i == menuFocus_ && hidden ? TFT_BLACK : rgb(here ? theme::accent : hidden ? theme::bg : theme::card));
    text(kPages[p].icon, x, y, 60, Icon, here ? theme::ink : hidden ? theme::faint : menuEdit_ && (map || !i) ? theme::dim : theme::text);
  };
  for (int i = 0; i < n; i++) {
    if (i == menuDrag_) continue;
    const float a = (i * 360.0f / n - 90) * (float)M_PI / 180;
    draw(i, C + (int)lroundf(cosf(a) * kRingR * grown), C + (int)lroundf(sinf(a) * kRingR * grown), kIconR);
  }
  if (grown < 1) return;
  const bool map = menuFocus_ == n - 1, hidden = !map && row.hidden(menuFocus_);
  text(kPages[map ? (int)Map : pageOf(row.at(menuFocus_))].name, C, menuEdit_ ? 176 : 204, 230, Medium, hidden ? theme::dim : theme::text);
  if (menuEdit_) {
    text(!menuFocus_ ? "is always first" : map ? "has its own buttons" : hidden ? "is hidden" : "is shown", C, 206, 230, Small, hidden ? theme::warn : theme::dim);
    text("Tap to hide or show", C, 238, 230, Small, theme::faint);
    text("Drag to move", C, 260, 230, Small, theme::faint);
  } else {
    text(hidden ? "hidden, tap to open" : "Tap a page", C, 236, 230, Small, theme::dim);
  }
  c_.fillSmoothRoundRect(C - kPillW / 2, kPillY, kPillW, kPillH, kPillH / 2, rgb(menuEdit_ ? theme::accent : theme::card));
  text(menuEdit_ ? "Done" : "Edit", C, kPillY + kPillH / 2, kPillW - 16, Medium, menuEdit_ ? theme::ink : theme::text);
  if (menuDrag_ >= 0) draw(menuDrag_, menuX_, menuY_, kIconR + 6);
}

void Ui::menuNext() {
  const int n = row.size() + 1;
  do menuFocus_ = (menuFocus_ + 1) % n;
  while (menuFocus_ < n - 1 && row.hidden(menuFocus_) && !menuEdit_);
  dirty_ = true;
}

void Ui::menuGo(int i) {
  dirty_ = true;
  if (i < 0) return;
  menuFocus_ = i;
  buzz(20);
  if (menuEdit_) {
    if (i < row.size() && row.toggle(i)) rowChanged();
    return;
  }
  const int p = i == row.size() ? (int)Map : pageOf(row.at(i));
  closeMenu();
  if (p == page_) return;
  if (p == Map) openMap(page_);
  else setPage(p);
}

void Ui::menuTap(int x, int y) {
  if (abs(x - C) < kPillW / 2 + 14 && abs(y - kPillY - kPillH / 2) < kPillH / 2 + 12) {
    menuEdit_ = !menuEdit_;
    buzz(15);
    dirty_ = true;
    return;
  }
  menuGo(menuAt(x, y));
}

void Ui::menuTouch(bool down, int x, int y) {
  if (menuSkip_) {
    menuSkip_ = down;
    return;
  }
  if (down) {
    if (!menuDown_) {
      menuDown_ = true;
      menuMoved_ = menuHeld_ = false;
      menuDrag_ = -1;
      x0_ = x, y0_ = y;
      menuDownAt_ = plat::ms();
    }
    menuX_ = x, menuY_ = y;
    if (!menuMoved_ && hypotf(x - x0_, y - y0_) > kDragFrom) {
      menuMoved_ = true;
      if (const int i = menuAt(x0_, y0_); menuEdit_ && i > 0 && i < row.size()) menuDrag_ = menuFocus_ = i;
    }
    if (menuDrag_ >= 0) {
      const int to = std::clamp(menuAt(x, y), -1, row.size() - 1);
      if (to > 0 && row.move(menuDrag_, to)) menuDrag_ = menuFocus_ = to, buzz(10);
      dirty_ = true;
    }
    return;
  }
  if (!menuDown_) return;
  menuDown_ = false;
  if (menuDrag_ >= 0) {
    menuDrag_ = -1;
    dirty_ = true;
    note("menumove");
    rowChanged();
  } else if (!menuMoved_ && !menuHeld_) {
    note("menutap");
    menuTap(x0_, y0_);
  } else if (menuMoved_ && !menuHeld_ && !menuEdit_ && menuY_ - y0_ > 50 && abs(menuX_ - x0_) < menuY_ - y0_) {
    closeMenu();  // back down
  }
}

// An icon under a finger that waits: that also starts moving them, like on a phone.
void Ui::watchMenu() {
  if (!menu_ || !menuDown_ || menuMoved_ || menuHeld_ || plat::ms() - menuDownAt_ < kHoldMs) return;
  menuHeld_ = true;
  const int i = menuAt(x0_, y0_);
  if (i <= 0 || i >= row.size()) return;
  menuEdit_ = true;
  menuDrag_ = menuFocus_ = i;
  buzz(25);
  dirty_ = true;
}
