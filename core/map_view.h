// Slippy map: downloads tiles in the background, keeps the last ones in PSRAM and draws them dark.
#pragma once
#include <atomic>
#include <list>
#include <mutex>
#include <string>

#include "gfx.h"

class MapView {
 public:
  explicit MapView(const std::string& tileUrl) : customUrl_(tileUrl) {}
  void run(std::function<bool()> online);  // download loop, never returns
  void stop() { stop_ = true; }

  void draw(M5Canvas& c);  // tiles only
  void setView(double lat, double lon, int zoom);
  void fit(double latMin, double latMax, double lonMin, double lonMax);
  void pan(int dx, int dy);
  void zoomBy(int d);
  void project(double lat, double lon, int& x, int& y) const;
  bool consumeNewTiles() { return fresh_.exchange(false); }
  bool loading() const { return pending_ > 0; }
  const char* attribution() const;
  int zoom() const { return zoom_; }

 private:
  struct Tile {
    int z, x, y;
    uint32_t retryAt = 0;
    std::unique_ptr<M5Canvas> img;
  };
  bool usePdok() const;
  std::string url(int z, int x, int y) const;
  bool load(int z, int x, int y);

  std::string customUrl_;
  mutable std::mutex mutex_;
  std::list<Tile> tiles_;     // most recently used first
  struct Want { int z, x, y; };
  std::vector<Want> wanted_;  // nearest to the centre first
  double cx_ = 0.5, cy_ = 0.5;  // centre in Mercator units, 0..1
  int zoom_ = 14;
  std::atomic<bool> fresh_{false}, stop_{false};
  std::atomic<int> pending_{0};
};
