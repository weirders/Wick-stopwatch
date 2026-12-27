#include "page_row.h"

int PageRow::find(char page) const {
  for (int i = 0; i < size(); i++)
    if (at(i) == page) return i;
  return -1;
}

void PageRow::load(const std::string& kept) {
  row_ = all_.substr(0, 1);
  for (char c : kept)
    if (all_.find(lower(c)) != std::string::npos && find(lower(c)) < 0) row_ += c;
  for (size_t i = 1; i < all_.size(); i++)  // a new page stands behind the one it belongs to
    if (find(all_[i]) < 0) row_.insert(find(all_[i - 1]) + 1, 1, all_[i]);
}

std::string PageRow::shown() const {
  std::string s;
  for (char c : row_)
    if (c == lower(c)) s += c;
  return s;
}

char PageRow::step(char from, int by) const {
  int i = find(from);
  if (i < 0) return at(0);
  do i = (i + by + size()) % size();
  while (hidden(i));
  return at(i);
}

bool PageRow::toggle(int i) {
  if (i <= 0 || i >= size()) return false;
  row_[i] = hidden(i) ? at(i) : row_[i] - 32;
  return true;
}

bool PageRow::move(int from, int to) {
  if (from <= 0 || to <= 0 || from >= size() || to >= size() || from == to) return false;
  const char c = row_[from];
  row_.erase(from, 1);
  row_.insert(to, 1, c);
  return true;
}
