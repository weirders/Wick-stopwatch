// What the screen shows while new firmware arrives, and how it went after the start.
#include <algorithm>

#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

bool Ui::updating() const {
  const auto p = updater ? updater->phase() : Updater::Phase::None;
  return p != Updater::Phase::None && p != Updater::Phase::Failed;
}

bool Ui::covered() const { return updating() || (updater && updater->phase() == Updater::Phase::Failed) || !newsTitle_.empty(); }

void Ui::uncover() {
  if (updating()) return;
  if (updater) updater->close();
  newsTitle_.clear();
  dirty_ = true;
}

void Ui::tell(const std::string& title, const std::string& line, bool good) {
  newsTitle_ = title, newsLine_ = line, newsGood_ = good;
  newsAt_ = plat::ms();
}

// True when it covers the screen.
bool Ui::drawUpdate() {
  if (!covered()) return false;
  const uint32_t now = plat::ms();
  const bool failed = updater && updater->phase() == Updater::Phase::Failed;
  if (updating()) {
    const int p = updater->phase() == Updater::Phase::Receiving ? updater->percent() : 100;
    drawClip(c_, C, 190, 210, Clip::Update, now);
    c_.fillArc(C, C, 228, 218, 0, 360, rgb(theme::card));
    if (p) c_.fillArc(C, C, 228, 218, 270, 270 + p * 3.6f, rgb(theme::accent));
    text(updater->phase() == Updater::Phase::Receiving ? std::to_string(p) + "%" : updater->phase() == Updater::Phase::Checking ? "Checking" : "Restarting", C, 330, 300, Medium, theme::text);
    text("Learning new tricks", C, 366, 300, Small, theme::dim);
    return true;
  }
  drawClip(c_, C, 160, 200, failed ? Clip::Error : newsGood_ ? Clip::Friends : Clip::Error, now - newsAt_);
  text(failed ? "The update did not work" : newsTitle_, C, 290, 420, Medium, failed || !newsGood_ ? theme::warn : theme::text);
  font(Small, theme::dim);
  int y = 326;
  std::string line = newsLine_;
  if (failed) {
    line = updater->why() + ". I still have the old version.";
    line[0] = toupper(line[0]);
  }
  for (auto& l : wrap(line, 330)) text(l, C, y, 350, Small, theme::dim), y += 28;
  return true;
}
