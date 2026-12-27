// Which Wi-Fi network the watch is on. It knows the one from settings.toml and the ones that were added on the watch, and joins
// whichever is in range. The radio itself is in main/wifi_radio.cpp. Everything here goes by step(), so nothing ever waits.
#pragma once
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct WifiNet {
  std::string name;
  int8_t rssi = -127;           // dBm, -127: not in range
  enum Lock : uint8_t { Open, Password, Company } lock = Password;  // Company: asks for a user name too, which does not work here
  bool known = false, home = false, joined = false;  // home: from settings.toml
};

class WifiRadio {
 public:
  virtual ~WifiRadio() = default;
  virtual bool scan() = 0;                      // WifiJoiner::scanned() comes later
  virtual bool connect(const std::string& name, const std::string& password) = 0;
  virtual void drop() = 0;
};

enum class JoinState : uint8_t { Off, Looking, Joining, Joined, WrongPassword, NotFound, Failed };

// For the page.
class WifiLink {
 public:
  virtual ~WifiLink() = default;
  virtual void watch(bool on) = 0;              // the page is open: keep looking what is in range
  virtual std::vector<WifiNet> nets() = 0;      // the one that is joined, then known ones, then by signal
  virtual void join(const std::string& name, const std::string& password) = 0;  // with the known password when there is one
  virtual void forget(const std::string& name) = 0;
  virtual JoinState state() = 0;                // of the last join() from here. Off: none
  virtual std::string current() = 0;            // the name of the network that it is on, or ""
};

class WifiJoiner : public WifiLink {
 public:
  static constexpr int kMost = 8;               // next to the one from settings.toml. After that the oldest one goes
  struct Save {                                 // as it is stored
    static constexpr uint32_t kVersion = 1;
    uint32_t version = kVersion;
    uint8_t count = 0, last = 0;                // last: 1 for the first one, 0 for the one from settings.toml
    struct { char name[33], password[65]; } nets[kMost] = {};
  };

  WifiJoiner(WifiRadio& radio) : radio_(radio) {}
  void begin(const std::string& home, const std::string& password, const Save* saved);
  void step(uint32_t now);
  void pause(bool on);                          // the radio is needed for something else, or it runs again
  bool takeSave(Save& s);                       // true when there is something new to store
  bool lost();                                  // it tried everything a few times
  int reason() { std::lock_guard l(mutex_); return reason_; }

  // From the radio, in any task.
  void scanned(std::vector<WifiNet> seen);
  void connected();                             // there is an address
  void disconnected(int reason);

  void watch(bool on) override;
  std::vector<WifiNet> nets() override;
  void join(const std::string& name, const std::string& password) override;
  void forget(const std::string& name) override;
  JoinState state() override;
  std::string current() override;

 private:
  struct Known {
    std::string name, password;
    uint32_t failedAt = 0;                      // 0: it did not
  };
  enum class Doing : uint8_t { Nothing, Scanning, Joining, On, Leaving };
  Known* find(const std::string& name);
  void start(const Known& k, uint32_t now, bool asked);
  void failed(int reason, uint32_t now);
  const Known* best(uint32_t now) const;

  WifiRadio& radio_;
  std::mutex mutex_;
  std::vector<Known> known_;                    // the first is from settings.toml, the newest is last
  std::vector<WifiNet> seen_;
  Known now_;                                   // being joined, or joined
  Known asked_;                                 // wanted by the user, and not started yet
  bool wants_ = false, isAsked_ = false, paused_ = true, watch_ = false, save_ = false, fresh_ = false;
  bool eventOn_ = false, eventOff_ = false, eventScan_ = false;
  int eventReason_ = 0, reason_ = 0, tries_ = 0, rounds_ = 0;
  Doing doing_ = Doing::Nothing;
  JoinState shown_ = JoinState::Off;
  uint32_t since_ = 0, nextAt_ = 0, scanAt_ = 0, scanFrom_ = 0, stepAt_ = 0;
  bool scanning_ = false;                       // the radio is busy with it
  std::string stored_;                          // what is in the flash, so it is not written again
  bool look(uint32_t now);
  std::string all() const;
};
