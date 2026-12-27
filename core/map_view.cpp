#include "map_view.h"

#include <math.h>

#include <algorithm>

#include "platform.h"

static constexpr int kTile = 256, kMaxTiles = 16;  // 16 x 128 KB = 2 MB of PSRAM

static double mercX(double lon) { return (lon + 180.0) / 360.0; }
static double mercY(double lat) {
  double r = lat * M_PI / 180.0;
  return (1.0 - asinh(tan(r)) / M_PI) / 2.0;
}
static double clampLat(double lat) { return std::clamp(lat, -85.0, 85.0); }

bool MapView::usePdok() const {
  double lon = cx_ * 360 - 180, lat = atan(sinh(M_PI * (1 - 2 * cy_))) * 180 / M_PI;
  return lon > 3.3 && lon < 7.2 && lat > 50.75 && lat < 53.6 && zoom_ >= 7;
}

const char* MapView::attribution() const {
  std::lock_guard<std::mutex> l(mutex_);
  if (!customUrl_.empty()) return "";
  return usePdok() ? "© Kadaster" : "© OpenStreetMap";
}

std::string MapView::url(int z, int x, int y) const {
  std::string u = !customUrl_.empty() ? customUrl_
                  : usePdok() ? "https://service.pdok.nl/brt/achtergrondkaart/wmts/v2_0/grijs/EPSG:3857/{z}/{x}/{y}.png"
                              : "https://tile.openstreetmap.org/{z}/{x}/{y}.png";
  for (auto [key, val] : {std::pair<const char*, int>{"{z}", z}, {"{x}", x}, {"{y}", y}}) {
    size_t p = u.find(key);
    if (p != std::string::npos) u.replace(p, 3, std::to_string(val));
  }
  return u;
}

void MapView::setView(double lat, double lon, int zoom) {
  std::lock_guard<std::mutex> l(mutex_);
  cx_ = mercX(lon);
  cy_ = mercY(clampLat(lat));
  zoom_ = std::clamp(zoom, 3, 18);
}

void MapView::fit(double latMin, double latMax, double lonMin, double lonMax) {
  double x0 = mercX(lonMin), x1 = mercX(lonMax), y0 = mercY(clampLat(latMax)), y1 = mercY(clampLat(latMin));
  double span = std::max({x1 - x0, y1 - y0, 1e-9});
  int z = (int)floor(log2(kScreen * 0.55 / (span * kTile)));
  std::lock_guard<std::mutex> l(mutex_);
  cx_ = (x0 + x1) / 2;
  cy_ = (y0 + y1) / 2;
  zoom_ = std::clamp(z, 3, 16);
}

void MapView::pan(int dx, int dy) {
  std::lock_guard<std::mutex> l(mutex_);
  double s = ldexp((double)kTile, zoom_);
  cx_ = std::clamp(cx_ - dx / s, 0.0, 1.0);
  cy_ = std::clamp(cy_ - dy / s, 0.0, 1.0);
}

void MapView::zoomBy(int d) {
  std::lock_guard<std::mutex> l(mutex_);
  zoom_ = std::clamp(zoom_ + d, 3, 18);
}

void MapView::project(double lat, double lon, int& x, int& y) const {
  std::lock_guard<std::mutex> l(mutex_);
  double s = ldexp((double)kTile, zoom_);
  x = (int)lround((mercX(lon) - cx_) * s) + kScreen / 2;
  y = (int)lround((mercY(clampLat(lat)) - cy_) * s) + kScreen / 2;
}

void MapView::draw(M5Canvas& c) {
  std::lock_guard<std::mutex> l(mutex_);
  c.fillScreen(c.color888(24, 26, 30));
  double s = ldexp((double)kTile, zoom_);
  int64_t left = (int64_t)floor(cx_ * s) - kScreen / 2, top = (int64_t)floor(cy_ * s) - kScreen / 2;
  int n = 1 << zoom_;
  wanted_.clear();
  uint32_t now = plat::ms();
  int waiting = 0;
  for (int64_t ty = top >> 8; ty <= (top + kScreen - 1) >> 8; ty++) {
    for (int64_t tx = left >> 8; tx <= (left + kScreen - 1) >> 8; tx++) {
      if (tx < 0 || ty < 0 || tx >= n || ty >= n) continue;
      auto it = std::find_if(tiles_.begin(), tiles_.end(),
                             [&](const Tile& t) { return t.z == zoom_ && t.x == tx && t.y == ty; });
      if (it != tiles_.end()) {
        tiles_.splice(tiles_.begin(), tiles_, it);
        it = tiles_.begin();
        if (it->img) {
          it->img->pushSprite(&c, (int)(tx * 256 - left), (int)(ty * 256 - top));
          continue;
        }
        if ((int32_t)(now - it->retryAt) < 0) {
          waiting++;
          continue;
        }
      }
      wanted_.push_back({zoom_, (int)tx, (int)ty});
    }
  }
  double mx = cx_ * n - 0.5, my = cy_ * n - 0.5;
  std::sort(wanted_.begin(), wanted_.end(), [&](const Want& a, const Want& b) {
    return hypot(a.x - mx, a.y - my) < hypot(b.x - mx, b.y - my);
  });
  pending_ = wanted_.size() + waiting;
}

bool MapView::load(int z, int x, int y) {
  std::string u;
  {
    std::lock_guard<std::mutex> l(mutex_);
    u = url(z, x, y);
  }
  std::vector<uint8_t> png;
  if (!plat::httpGet(u, png)) {
    plat::log("map: no answer for %s", u.c_str());
    return false;
  }
  auto img = std::make_unique<M5Canvas>();
  img->setPsram(true);
  img->setColorDepth(16);
  if (!img->createSprite(kTile, kTile)) return false;
  img->fillScreen(TFT_WHITE);
  if (!img->drawPng(png.data(), png.size(), 0, 0)) {
    plat::log("map: could not draw %s", u.c_str());
    return false;
  }
  // Dark version: invert the brightness, keep a hint of colour. Lit pixels cost battery on an AMOLED.
  auto* px = (lgfx::swap565_t*)img->getBuffer();
  for (int i = 0; i < kTile * kTile; i++) {
    int r = px[i].R8(), g = px[i].G8(), b = px[i].B8();
    int lum = (r * 77 + g * 150 + b * 29) >> 8;
    int d = 255 - lum;
    d = 22 + d * 200 / 255;
    int k = d - lum;
    auto mix = [&](int v) { return std::clamp((d * 3 + (v + k)) / 4, 0, 255); };
    px[i].set(mix(r), mix(g), std::clamp(mix(b) + 6, 0, 255));
  }
  std::lock_guard<std::mutex> l(mutex_);
  tiles_.remove_if([&](const Tile& t) { return t.z == z && t.x == x && t.y == y; });
  tiles_.push_front(Tile{z, x, y, 0, std::move(img)});
  while (tiles_.size() > kMaxTiles) tiles_.pop_back();
  return true;
}

void MapView::run(std::function<bool()> online) {
  while (!stop_) {
    Want w{};
    bool have = false;
    if (online()) {
      std::lock_guard<std::mutex> l(mutex_);
      if (!wanted_.empty()) {
        w = wanted_.front();
        wanted_.erase(wanted_.begin());
        have = true;
      }
    }
    if (!have) {
      plat::sleepMs(60);
      continue;
    }
    if (!load(w.z, w.x, w.y)) {
      std::lock_guard<std::mutex> l(mutex_);
      tiles_.remove_if([&](const Tile& t) { return t.z == w.z && t.x == w.x && t.y == w.y; });
      tiles_.push_front(Tile{w.z, w.x, w.y, plat::ms() + 15000, nullptr});
      while (tiles_.size() > kMaxTiles) tiles_.pop_back();
    }
    fresh_ = true;
  }
}
