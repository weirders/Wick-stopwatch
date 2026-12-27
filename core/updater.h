// New firmware over Wi-Fi. The PC (setup.py update) connects to the watch and sends it. Only a PC that has the key, which it
// gave to the watch once over USB, is listened to.
//
// Lines of text over TCP, port kPort. The watch speaks first:
//   watch: STOPWATCH 1 NONCE BUILD TAILNET-ADDRESS     BUILD: the first 16 hex digits of the hash in the running firmware
//   PC:    HELLO MAC                                   only to try the key. MAC = HMAC-SHA256(key, "HELLO NONCE")
//   PC:    UPDATE SIZE SHA256 MAC                      MAC = HMAC-SHA256(key, "UPDATE NONCE SIZE SHA256")
//   watch: OK, or NO and why
//   PC:    the file.  watch: AT PERCENT now and then, at the end DONE, or NO and why
// To be found on a home network it answers "STOPWATCH?" over UDP on the same port with "STOPWATCH!".
#pragma once
#include <array>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>

class Updater {
 public:
  static constexpr int kPort = 8471;
  static constexpr size_t kKeySize = 32;
  static constexpr size_t kMinSize = 100 * 1024;
  using Key = std::array<uint8_t, kKeySize>;
  enum class Phase { None, Receiving, Checking, Restarting, Failed };

  // Where the file goes. What it says in why is for the user.
  struct Store {
    virtual ~Store() = default;
    virtual bool begin(size_t size, std::string& why) = 0;
    virtual bool write(const uint8_t* data, size_t n, std::string& why) = 0;
    virtual bool finish(std::string& why) = 0;  // the next start is with the new one
    virtual void abort() = 0;
  };
  struct Machine {
    std::string build;
    std::function<std::string()> tailnetAddress;  // empty: there is none
    std::function<std::string()> busy;            // why it cannot be done now, or empty
    std::function<void()> known;                  // a PC with the key was here, so this firmware can be replaced
  };

  void setKey(const Key& k);
  // Waits for the PC. Listens only while up() says that there is a network, and only once there is a key.
  void run(const std::function<bool()>& up, Store& store, const Machine& machine);

  Phase phase() const { return phase_; }
  int percent() const { return percent_; }
  std::string why() const;
  void close();  // forget how the last one went

 private:
  bool key(Key& k) const;
  void serve(int fd, Store& store, const Machine& machine);
  bool receive(int fd, size_t size, const std::string& sha, Store& store);
  void set(Phase p, const std::string& why = "");

  mutable std::mutex mutex_;
  Key key_{};
  bool hasKey_ = false;
  std::string why_;
  std::atomic<Phase> phase_{Phase::None};
  std::atomic<int> percent_{0};
};
