// The collection of Signal safari, one monster of it, and the moment that a new one is caught.
#include <math.h>
#include <time.h>

#include <algorithm>

#include "fonts_data.h"
#include "monsters.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"

static constexpr int C = kScreen / 2;
static constexpr int kTop = 76, kCell = 92, kPicture = 84, kPerRow = 4, kHead = 66, kAfter = 90;
static constexpr uint32_t kMomentMs = 5000, kNetMs = 1500;
static constexpr int kMoments = 3;  // so many get their own moment, the others share one
static constexpr int32_t kShadow = 0x4A3A5E;
static uint32_t rgb(uint32_t v) { return lgfx::color888(v >> 16, v >> 8 & 255, v & 255); }

static const char* rarityName(Rarity r) {
  static const char* const names[] = {"Common", "Uncommon", "Rare", "Legendary"};
  return names[(int)r];
}
static uint32_t rarityColor(Rarity r) {
  static constexpr uint32_t colors[] = {theme::dim, theme::people[2], theme::people[0], theme::accent};
  return colors[(int)r];
}
static const std::vector<int>& ordered() {  // the common ones first
  static const std::vector<int> all = [] {
    std::vector<int> v(kMonsterCount);
    for (int i = 0; i < kMonsterCount; i++) v[i] = i;
    std::stable_sort(v.begin(), v.end(), [](int a, int b) { return kMonsters[a].rarity < kMonsters[b].rarity; });
    return v;
  }();
  return all;
}

std::string Ui::safariLine() const { return std::to_string(safari.count()) + " of " + std::to_string(kMonsterCount) + " monsters"; }

void Ui::lookForMonsters() {
  safari.look(spotter_, plat::ms(), dev_.clockValid ? time(nullptr) : 0);
  const auto more = safari.takeCaught();
  if (more.empty()) return;
  if (newOnes_.empty()) caughtAt_ = 0, caughtShown_ = 0;
  newOnes_.insert(newOnes_.end(), more.begin(), more.end());
  dirty_ = true;
}

bool Ui::catching() const {
  return page_ == Nearby && !newOnes_.empty() && (near_ == Near::Start || near_ == Near::Radar || near_ == Near::List) && scan_.state() != ScanState::Failed;
}

void Ui::nextCaught() {
  if (caughtShown_ < kMoments && newOnes_.size() > 1) newOnes_.erase(newOnes_.begin()), caughtShown_++;
  else newOnes_.clear(), caughtShown_ = 0;
  caughtAt_ = 0;
  dirty_ = true;
}

void Ui::drawCaught() {
  const uint32_t now = plat::ms();
  if (!caughtAt_) {
    caughtAt_ = std::max<uint32_t>(now, 1);
    buzz(caughtShown_ < kMoments && kMonsters[newOnes_[0]].rarity == Rarity::Legendary ? 120 : 40);
  }
  const uint32_t t = now - caughtAt_;
  if (t > kMomentMs) {
    nextCaught();
    return drawNearby();
  }
  if (caughtShown_ >= kMoments && newOnes_.size() > 1) {
    drawClip(c_, C, 160, 230, Clip::SafariCatch, t);
    text("And " + std::to_string(newOnes_.size()) + " more", C, 314, 380, Medium, theme::text);
    text("Tap to see your collection", C, 350, 380, Small, theme::dim);
    return;
  }
  const Monster& m = kMonsters[newOnes_[0]];
  drawClip(c_, C, 134, 240, m.clip, t);
  if (t < kNetMs) drawClip(c_, C, 134, 264, Clip::MonCaught, t);
  text(std::string("Caught: ") + m.name, C, 296, 400, Medium, theme::text);
  text(rarityName(m.rarity), C, 328, 300, Small, rarityColor(m.rarity));
  text(m.found, C, 358, 380, Small, theme::dim);
  if (newOnes_.size() > 1) text("and " + std::to_string(newOnes_.size() - 1) + " more", C, 396, 260, Small, theme::faint);
}

void Ui::tapCaught() {
  if (caughtShown_ >= kMoments && newOnes_.size() > 1) {
    nextCaught();
    openSafari();
    for (int i = 0; i < kMonsterCount; i++)  // to the first new one
      if (safari.fresh(ordered()[i])) {
        safariScroll_ = i < 2 * kPerRow ? 0 : kHead + (i / kPerRow - 1) * kCell;
        break;
      }
  } else {
    nextCaught();
  }
}

void Ui::openSafari() {
  near_ = Near::Safari;
  safariScroll_ = 0;
  buzz(15);
  dirty_ = true;
}

void Ui::closeSafari() {  // the pictures take half a megabyte
  pictures_.clear();
}

void Ui::openMonster(int at) {
  const int n = kMonsterCount;
  monsterAt_ = (at % n + n) % n;
  monsterFrom_ = plat::ms();
  near_ = Near::Monster;
  const int m = ordered()[monsterAt_];
  if (safari.fresh(m)) safari.seen(m);
  if (safari.takeChanged()) safariChanged();
  dirty_ = true;
}

// Drawing sixteen monsters takes long, so each is drawn once, and after that only copied.
M5Canvas* Ui::pictureOf(int m) {
  if (pictures_.empty()) pictures_.resize(kMonsterCount);
  Picture& p = pictures_[m];
  const bool has = safari.has(m);
  if (p.image && p.color == has) return p.image.get();
  if (!p.image) {
    auto image = std::make_unique<M5Canvas>();
    image->setPsram(true);
    image->setColorDepth(16);
    if (!image->createSprite(kPicture, kPicture)) return nullptr;
    p.image = std::move(image);
  }
  p.image->fillScreen(TFT_BLACK);
  drawClip(*p.image, kPicture / 2, kPicture / 2, kPicture, kMonsters[m].clip, 400, 0, Hat::None, has ? -1 : kShadow);
  p.color = has;
  return p.image.get();
}

void Ui::drawSafari() {
  const auto& all = ordered();
  const int rows = (kMonsterCount + kPerRow - 1) / kPerRow;
  safariScroll_ = std::clamp(safariScroll_, 0, std::max(0, kHead + rows * kCell + kAfter - (kScreen - kTop)));
  int drawn = 0;
  c_.setClipRect(0, kTop, kScreen, kScreen - kTop);
  text(safariLine(), C, kTop + 20 - safariScroll_, 380, Medium, theme::text);
  text(safari.count() == kMonsterCount ? "You have them all!" : "Find more with Nearby", C, kTop + 48 - safariScroll_, 340, Small, theme::dim);
  for (int i = 0; i < kMonsterCount; i++) {
    const int inRow = std::min(kPerRow, kMonsterCount - i / kPerRow * kPerRow);  // the last row stands in the middle
    const int x = C + (2 * (i % kPerRow) - inRow + 1) * kCell / 2, y = kTop + kHead + i / kPerRow * kCell + kCell / 2 - safariScroll_;
    if (y < kTop - kCell / 2 || y > kScreen + kCell / 2) continue;
    const int m = all[i];
    const bool ready = !pictures_.empty() && pictures_[m].image && pictures_[m].color == safari.has(m);
    if (!ready && ++drawn > 4) {  // the rest comes in the next picture
      dirty_ = true;
      continue;
    }
    if (M5Canvas* p = pictureOf(m)) p->pushSprite(&c_, x - kPicture / 2, y - kPicture / 2);
    if (safari.fresh(m)) c_.fillSmoothCircle(x + 30, y - 32, 7, rgb(theme::accent));
  }
  c_.clearClipRect();
  drawBack();
}

void Ui::drawMonster() {
  const int i = ordered()[monsterAt_];
  const Monster& m = kMonsters[i];
  const bool has = safari.has(i);
  drawBack();
  drawClip(c_, C, 166, 190, m.clip, has ? plat::ms() - monsterFrom_ : 400, 0, Hat::None, has ? -1 : kShadow);
  for (int side : {-1, 1}) text(side < 0 ? ICON_CHEVRON_LEFT : ICON_CHEVRON_RIGHT, C + side * 184, 166, 60, Icon, theme::faint);
  text(has ? m.name : "???", C, 284, 400, Medium, theme::text);
  text(rarityName(m.rarity), C, 312, 300, Small, rarityColor(m.rarity));
  text(m.found, C, 340, 410, Small, theme::dim);
  if (!has) return text("Not found yet", C, 372, 300, Small, theme::faint);
  font(Small, theme::text);
  int y = 368;
  for (auto& line : wrap(m.line, 330)) text(line, C, y, 350, Small, theme::text), y += 24;
  const auto& s = safari.save();
  std::string when;
  if (s.first[i] > 1) {
    const time_t t = s.first[i];
    struct tm l;
    localtime_r(&t, &l);
    char b[24];
    strftime(b, sizeof b, "%e %b", &l);
    when = std::string("Since ") + (b[0] == ' ' ? b + 1 : b) + ", ";
  }
  when += std::to_string(s.times[i]) + (s.times[i] == 1 ? " trip" : " trips");
  text(when, C, std::max(y, 416) + 4, 230, Small, theme::faint);
}

void Ui::tapSafari(int x, int y) {
  if (near_ == Near::Monster) {
    if (abs(x - C) > 110) openMonster(monsterAt_ + (x < C ? -1 : 1));
    return;
  }
  const int v = y - kTop - kHead + safariScroll_;
  if (y < kTop || v < 0) return;
  const int row = v / kCell, first = row * kPerRow, inRow = std::min(kPerRow, kMonsterCount - first);
  if (inRow <= 0) return;
  const int left = x - C + inRow * kCell / 2;
  if (left < 0 || left >= inRow * kCell) return;
  buzz(15);
  openMonster(first + left / kCell);
}
