// The sightings on the flash. When it is full, the oldest ones make room. For the computer it looks like one CSV file, which is
// made while it is read, and that file can stand on a small drive that only exists as an answer to questions.
#pragma once
#include <functional>
#include <vector>

#include "spotter.h"

struct LogFlash {  // its size is a whole number of sectors
  static constexpr size_t kSector = 4096;
  virtual ~LogFlash() = default;
  virtual size_t size() const = 0;
  virtual bool read(size_t at, void* to, size_t n) = 0;
  virtual bool write(size_t at, const void* from, size_t n) = 0;
  virtual bool erase(size_t at) = 0;  // one sector
};

class SpotLog {
 public:
  struct Entry {
    uint32_t time = 0;  // seconds since 1970, 0: the clock was not set
    uint8_t mac[6] = {};
    int8_t rssi = 0;
    uint8_t kind = 0, channel = 0, lock = 0, away = 0, check = 0;
    char name[32] = {};  // without a zero at the end when it is full
  };
  static_assert(sizeof(Entry) == 48);
  static constexpr size_t kPerSector = LogFlash::kSector / sizeof(Entry) - 1;  // the first place is the header

  explicit SpotLog(LogFlash& f) : flash_(f) {}
  void open();                       // finds the end. Slow the first time, does nothing after that
  bool opened() const { return open_; }
  bool add(const Entry& e);
  void clear();                      // starts again. What was there cannot be read any more by this class
  size_t count() const;
  size_t room() const { return (sectors() - 1) * kPerSector; }
  static Entry entry(const Found& f, uint32_t time);

  // The CSV file. prepare() counts how long it is; nothing may be added while it is read.
  size_t prepare();
  size_t readCsv(size_t at, char* to, size_t n);

 private:
  struct Header {
    static constexpr uint32_t kMagic = 0x57534C31;
    uint32_t magic, number, oldest;  // number: goes up by one each sector. oldest: the first one since the log was cleared
    uint32_t free[9];
  };
  static_assert(sizeof(Header) == sizeof(Entry));
  size_t sectors() const { return flash_.size() / LogFlash::kSector; }
  size_t place(uint32_t number) const { return number % sectors() * LogFlash::kSector; }
  uint32_t oldest() const;
  bool begin(uint32_t number, uint32_t oldest);
  std::string sector(uint32_t number);

  LogFlash& flash_;
  bool open_ = false;
  uint32_t number_ = 0, oldest_ = 0;
  size_t used_ = 0;                  // entries in the last sector
  std::vector<uint32_t> starts_;     // where each sector begins in the file
  std::string text_;                 // of the sector that was read last
  uint32_t textOf_ = 0;
  bool hasText_ = false;
};

// A drive of 32 MB with FAT16 and one file, that cannot be written.
class LogDrive {
 public:
  static constexpr uint32_t kBlock = 512, kPerCluster = 8, kFatBlocks = 32, kRootBlocks = 32, kClusters = 8000;
  static constexpr uint32_t kRoot = 1 + 2 * kFatBlocks, kData = kRoot + kRootBlocks, kBlocks = kData + kClusters * kPerCluster;
  LogDrive(size_t fileSize, uint32_t time, std::function<size_t(size_t at, char* to, size_t n)> read)
      : size_(std::min<size_t>(fileSize, kClusters * kPerCluster * kBlock)), time_(time), read_(std::move(read)) {}
  void block(uint32_t number, uint8_t* to);

 private:
  size_t size_;
  uint32_t time_;
  std::function<size_t(size_t, char*, size_t)> read_;
};
