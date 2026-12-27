// The watch as a keyboard for a computer. The Bluetooth side is in main/keyboard.cpp, the simulator has a pretend one.
#pragma once
#include <cstdint>
#include <string>

enum class PcState : uint8_t {
  Off,
  Starting,
  Looking,    // a computer that knows the watch may connect
  Pairing,    // a new one may
  Connected,
  Failed,     // Bluetooth did not start
};

struct KeyPress {
  uint8_t mods = 0, code = 0;  // as in the USB keyboard tables. mods: 1 ctrl, 2 shift, 4 alt, 8 windows
};
bool parseKeys(const std::string& text, KeyPress& out);  // "ctrl+shift+m"

namespace keys {
constexpr KeyPress right = {0, 0x4F}, left = {0, 0x50};
constexpr uint16_t volumeUp = 0xE9, volumeDown = 0xEA, playPause = 0xCD;  // these three are media keys
}  // namespace keys

class PcLink {
 public:
  virtual ~PcLink() = default;
  virtual void want(bool on) = 0;           // off: lets go of the computer
  virtual void pair(bool on) = 0;           // let a new computer in, for two minutes
  virtual PcState state() const = 0;
  virtual std::string why() const { return ""; }  // what went wrong, with Failed
  virtual bool press(KeyPress key) = 0;     // false: there is no computer to send it to
  virtual bool media(uint16_t usage) = 0;
};
