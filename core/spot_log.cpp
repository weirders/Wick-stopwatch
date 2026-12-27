#include "spot_log.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <algorithm>

static constexpr char kHead[] = "time,type,name,device,maker,address,signal dBm,channel,security,owner,fixed address\r\n";
static constexpr size_t kHeadSize = sizeof kHead - 1;

static uint8_t checkOf(SpotLog::Entry e) {
  e.check = 0;
  uint8_t sum = 0x5A;
  for (size_t i = 0; i < sizeof e; i++) sum = (sum << 1 | sum >> 7) ^ ((const uint8_t*)&e)[i];
  return sum == 0xFF ? 0 : sum;
}

SpotLog::Entry SpotLog::entry(const Found& f, uint32_t time) {
  Entry e;
  e.time = time;
  memcpy(e.mac, f.mac, 6);
  e.rssi = f.rssi;
  e.kind = (uint8_t)f.kind, e.channel = f.channel, e.lock = f.lock;
  e.away = (uint8_t)f.away | (f.lasting ? 0x80 : 0);
  if (!f.channel && f.company != Sight::kNoCompany) e.away |= 0x40, e.channel = f.company, e.lock = f.company >> 8;
  const size_t n = strnlen(f.name, sizeof e.name), kind = strlen(f.label);
  memcpy(e.name, f.name, n);
  if (kind && n + 4 < sizeof e.name) e.name[n] = 1, memcpy(e.name + n + 1, f.label, std::min(kind, sizeof e.name - n - 1));
  return e;
}

bool SpotLog::begin(uint32_t number, uint32_t oldest) {
  Header h;
  memset(&h, 0xFF, sizeof h);
  h.magic = Header::kMagic, h.number = number, h.oldest = oldest;
  number_ = number, oldest_ = oldest, used_ = 0;
  return flash_.erase(place(number)) && flash_.write(place(number), &h, sizeof h);
}

void SpotLog::open() {
  if (open_) return;
  open_ = true;
  bool any = false;
  for (size_t i = 0; i < sectors(); i++) {
    Header h;
    if (!flash_.read(i * LogFlash::kSector, &h, sizeof h) || h.magic != Header::kMagic || h.number % sectors() != i) continue;
    if (!any || (int32_t)(h.number - number_) > 0) number_ = h.number, oldest_ = h.oldest;
    any = true;
  }
  if (!any) return void(begin(0, 0));
  Entry e;
  for (used_ = kPerSector; used_; used_--) {  // from the end, so a place that was half written stays unused
    if (!flash_.read(place(number_) + used_ * sizeof e, &e, sizeof e)) break;
    const uint8_t* b = (const uint8_t*)&e;
    if (!std::all_of(b, b + sizeof e, [](uint8_t v) { return v == 0xFF; })) break;
  }
}

bool SpotLog::add(const Entry& entry) {
  open();
  hasText_ = false;
  if (used_ >= kPerSector && !begin(number_ + 1, oldest())) return false;
  Entry e = entry;
  e.check = checkOf(e);
  return flash_.write(place(number_) + ++used_ * sizeof e, &e, sizeof e);
}

void SpotLog::clear() {
  open();
  hasText_ = false;
  begin(number_ + 1, number_ + 1);
}

// The sector after the last one is the next to be erased, and its content does not count any more once that happened.
uint32_t SpotLog::oldest() const {
  const uint32_t most = sectors() - 1;
  return number_ - oldest_ > most ? number_ - most : oldest_;
}

size_t SpotLog::count() const { return open_ ? (number_ - oldest()) * kPerSector + used_ : 0; }

std::string SpotLog::sector(uint32_t number) {
  std::vector<Entry> all(kPerSector + 1);
  std::string out;
  if (!flash_.read(place(number), all.data(), all.size() * sizeof(Entry))) return out;
  Header h;
  memcpy(&h, all.data(), sizeof h);
  if (h.magic != Header::kMagic || h.number != number) return out;
  out.reserve(kPerSector * 100);
  for (size_t i = 1; i <= kPerSector; i++) {
    const Entry& e = all[i];
    if (e.check != checkOf(e) || e.kind >= (uint8_t)Spot::kCount) continue;
    char b[96];
    if (e.time) {
      const time_t t = e.time;
      tm l;
      localtime_r(&t, &l);
      out.append(b, strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &l));
    }
    out += ',';
    out += spotName((Spot)e.kind);
    out += ",\"";
    const size_t all32 = strnlen(e.name, sizeof e.name);
    const char* mark = (const char*)memchr(e.name, 1, all32);  // behind it is what kind of device it is
    const size_t n = mark ? mark - e.name : all32;
    // A name is chosen by a stranger. A spreadsheet would run one that looks like a formula.
    if (n && strchr("=+-@", e.name[0])) out += '\'';
    for (size_t k = 0; k < n; k++) {
      if (e.name[k] == '"') out += '"';
      out += e.name[k];
    }
    out += "\",";
    auto quoted = [&](const char* s, size_t size) {
      out += '"';
      for (size_t k = 0; k < size; k++) out += s[k] == '"' ? '\'' : s[k];
      out += "\",";
    };
    quoted(mark ? mark + 1 : "", mark ? all32 - n - 1 : 0);
    const bool company = e.away & 0x40;  // Bluetooth has no channel in here, so the number of the company is there
    const char* maker = company ? companyName(e.channel | e.lock << 8) : e.away & 0x80 ? makerOf(e.mac) : "";
    quoted(maker, strlen(maker));
    snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X,%d,", e.mac[0], e.mac[1], e.mac[2], e.mac[3], e.mac[4], e.mac[5], e.rssi);
    out += b;
    if (e.channel && !company) out += std::to_string(e.channel);
    out += ',';
    if (!company) out += lockName(e.lock);
    const int away = e.away & 0x3F;
    out += away == (int)Away::Yes ? ",away," : away == (int)Away::No ? ",near," : ",,";
    out += e.away & 0x80 ? "yes\r\n" : "no\r\n";
  }
  return out;
}

size_t SpotLog::prepare() {
  open();
  starts_.assign(1, kHeadSize);
  for (uint32_t n = oldest(); (int32_t)(number_ - n) >= 0; n++) starts_.push_back(starts_.back() + sector(n).size());
  hasText_ = false;
  return starts_.back();
}

size_t SpotLog::readCsv(size_t at, char* to, size_t n) {
  size_t done = 0;
  while (done < n && !starts_.empty() && at < starts_.back()) {
    if (at < kHeadSize) {
      const size_t k = std::min(n - done, kHeadSize - at);
      memcpy(to + done, kHead + at, k);
      done += k, at += k;
      continue;
    }
    const size_t i = std::upper_bound(starts_.begin(), starts_.end(), at) - starts_.begin() - 1;
    if (!hasText_ || textOf_ != oldest() + i) text_ = sector(textOf_ = oldest() + i), hasText_ = true;
    const size_t from = at - starts_[i];
    if (from >= text_.size()) break;
    const size_t k = std::min(n - done, text_.size() - from);
    memcpy(to + done, text_.data() + from, k);
    done += k, at += k;
  }
  return done;
}

void LogDrive::block(uint32_t number, uint8_t* b) {
  memset(b, 0, kBlock);
  auto put16 = [&](size_t at, uint32_t v) { b[at] = v, b[at + 1] = v >> 8; };
  auto put32 = [&](size_t at, uint32_t v) { put16(at, v), put16(at + 2, v >> 16); };
  const uint32_t used = (size_ + kPerCluster * kBlock - 1) / (kPerCluster * kBlock);
  if (number == 0) {
    memcpy(b, "\xEB\x3C\x90MSDOS5.0", 11);
    put16(11, kBlock), b[13] = kPerCluster, put16(14, 1), b[16] = 2, put16(17, kRootBlocks * kBlock / 32);
    if (kBlocks < 65536) put16(19, kBlocks);
    else put32(32, kBlocks);
    b[21] = 0xF8, put16(22, kFatBlocks), put16(24, 63), put16(26, 255);
    b[36] = 0x80, b[38] = 0x29, put32(39, time_ ^ size_);
    memcpy(b + 43, "WICK LOG   FAT16   ", 19);
    b[510] = 0x55, b[511] = 0xAA;
  } else if (number < kRoot) {
    const uint32_t first = (number - 1) % kFatBlocks * (kBlock / 2);
    for (uint32_t i = 0; i < kBlock / 2; i++) {
      const uint32_t c = first + i;
      put16(i * 2, c == 0 ? 0xFFF8 : c == 1 ? 0xFFFF : c - 2 >= used ? 0 : c - 1 == used ? 0xFFFF : c + 1);
    }
  } else if (number == kRoot) {
    const time_t t = time_;
    tm l;
    localtime_r(&t, &l);
    const uint32_t stamp = l.tm_year < 80 ? 0x21u << 16 : (uint32_t)((l.tm_year - 80) << 9 | (l.tm_mon + 1) << 5 | l.tm_mday) << 16 | l.tm_hour << 11 | l.tm_min << 5 | l.tm_sec / 2;
    memcpy(b, "WICK LOG   ", 11), b[11] = 8, put32(22, stamp);
    memcpy(b + 32, "WICK-LOGCSV", 11), b[32 + 11] = 1;
    put32(32 + 22, stamp), put32(32 + 14, stamp), put16(32 + 26, used ? 2 : 0), put32(32 + 28, size_);
  } else if (number >= kData && number < kBlocks) {
    const size_t at = (size_t)(number - kData) * kBlock;
    if (at < size_) read_(at, (char*)b, std::min<size_t>(kBlock, size_ - at));
  }
}
