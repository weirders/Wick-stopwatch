// The order of the pages, and which of them are hidden. Every page is a letter, so an order that was kept still fits when a
// newer firmware has more pages. A capital letter is a hidden page.
#pragma once
#include <string>

class PageRow {
 public:
  explicit PageRow(std::string all) : all_(std::move(all)), row_(all_) {}  // the first page always is the first, and never hidden
  void load(const std::string& kept);
  const std::string& save() const { return row_; }

  int size() const { return row_.size(); }
  char at(int i) const { return lower(row_[i]); }
  bool hidden(int i) const { return row_[i] != at(i); }
  int find(char page) const;
  std::string shown() const;               // the pages you swipe through
  char step(char from, int by) const;      // also from a hidden page, then it goes on from its place
  bool toggle(int i);                      // hides or shows, false when this page has to stay
  bool move(int from, int to);

 private:
  static char lower(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
  std::string all_, row_;
};
