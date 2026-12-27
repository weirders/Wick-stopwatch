// The link with the web app in a browser, over Bluetooth. Bluetooth's own pairing is not used, because a computer that pairs
// takes the watch for a keyboard. So the two make a key themselves: both show the same six digits, and the user says on the
// watch that they are the same. After that everything is encrypted, and only a browser with such a key gets in.
//
// Packets: a byte (1: a message starts, 2: it ends) and a piece of the message. The first letter of a message, from the app:
//   H id(8) nonce(16)                   I am this one
//   P hash(32)                          I want to be added. The hash of what comes in R, so nobody can fit the digits afterwards
//   R key(65) nonce(16) id(8) name
//   E ...                               sealed
// From the watch:
//   K nonce(16)                         I know you, everything after this is sealed
//   U                                   I do not know you
//   Q key(65) nonce(16)                 the answer to P
//   Y  N                                the user said yes, or no. N also: not now
//   E ...
// Sealed is J and JSON, or from the watch P flags(1) width(2) height(2) and a picture, see send().
#pragma once
#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "platform.h"

class AppRadio {
 public:
  enum class State : uint8_t { Off, Starting, Waiting, Connected, Failed };
  virtual ~AppRadio() = default;
  virtual void want(bool on) = 0;
  virtual State state() const = 0;
  virtual size_t packet() const = 0;                       // the longest that fits, 0: nobody listens
  virtual bool send(const uint8_t* d, size_t n) = 0;       // false: no room, try again later
  virtual void drop() = 0;
  virtual std::string why() const { return ""; }
};

class AppLink {
 public:
  static constexpr int kPeers = 4;
  static constexpr int kSide = 233;                        // the picture is half as wide and high as the screen
  enum class Phase : uint8_t { Off, Starting, Waiting, Asking, Connected, Failed };  // Asking: the user compares the digits
  struct Save {
    static constexpr uint32_t kMagic = 0x41505031;
    uint32_t magic, count;
    struct { uint8_t id[8], key[32]; char name[24]; } peer[kPeers];
  };

  explicit AppLink(AppRadio& r) : radio_(r) {}

  // From the radio.
  void opened();
  void closed();
  void feed(const uint8_t* d, size_t n);

  void run();                                              // for a task of its own, never ends

  // For the screens.
  Phase phase() const;
  std::string why() const { return radio_.why(); }
  std::string name() const;                                // of the browser
  int code() const { return code_; }                       // the six digits, while Asking
  void answer(bool yes);
  void open(bool yes) { open_ = yes; }                     // new browsers may ask, only while the page for it is on the screen
  int peers() const;
  void forget();
  bool takeSave(Save& s);                                  // the known browsers changed: keep them
  void restore(const Save& s);

  bool linked() const { return linked_; }
  bool command(std::string& json);                         // the next thing the app asks for
  void tell(std::string json);                             // in this order
  void state(std::string json);                            // only the last one counts
  void watch(bool on) { watched_ = on; }                   // the app shows the screen
  uint16_t* frame();                                       // where the next picture goes, null: not now
  void frameReady();

 private:
  struct Bytes : std::vector<uint8_t> { using vector::vector; };
  void step();
  void take(const Bytes& m);
  void welcome(const uint8_t nonceA[16], const uint8_t nonceW[16], const uint8_t key[32]);
  void queue(char kind, std::initializer_list<std::string_view> parts);
  void sealed(char kind, const std::string& body);
  void next();                                             // makes the next message, when there is one
  void pump();
  void reset();
  void lose() { radio_.drop(); }

  AppRadio& radio_;
  mutable std::mutex mutex_;                               // for the four below, the browsers and the name
  std::deque<Bytes> inbox_;                                // empty: a new connection
  std::deque<std::string> commands_, news_;
  std::string state_;
  Save save_ = {Save::kMagic, 0, {}};
  std::string name_;
  bool saveIt_ = false;

  std::atomic<bool> linked_{false}, open_{false}, watched_{false}, ready_{false}, asking_{false};
  std::atomic<int> code_{0}, said_{0};                     // said_: 1 yes, -1 no

  // The rest belongs to the task.
  Bytes in_, plain_;
  std::deque<Bytes> out_;
  size_t sent_ = 0;
  uint64_t inCount_ = 0, outCount_ = 0;
  uint8_t keyIn_[32], keyOut_[32];
  plat::Ecdh* ecdh_ = nullptr;
  uint8_t hash_[32], ourKey_[65], ourNonce_[16];
  Bytes theirs_;                                           // R, while the user compares
  uint8_t secret_[32];
  uint16_t *frame_ = nullptr, *shown_ = nullptr;           // the new picture, and what the app has
  uint8_t* small_ = nullptr;
  bool key_ = true;                                        // the next picture has to stand on its own
  uint32_t frameAt_ = 0;
};
