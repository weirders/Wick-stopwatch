// Recognises what sends Bluetooth and Wi-Fi nearby: trackers, drones, cameras, networks. It only gets what the radio heard and
// sends nothing. The patterns for trackers and drones come from AirGuard, Dragon Detector (MIT) and OpenDroneID, the
// lists of makers and devices from tools/make_ids.py. The radio is in main/scanner.cpp.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

// The numbers are in the log on the flash, so new ones go at the end.
enum class Spot : uint8_t { Wifi, Bluetooth, FindMy, SmartTag, GoogleTag, Tile, Chipolo, Pebblebee, OtherTag, Drone, Camera, Glasses, Flipper, Beacon, SmartHome, Station, kCount };
const char* spotName(Spot s);
enum class SpotGroup : uint8_t { Special, Home, Wifi, Other };  // Special: trackers and other things to look at first
SpotGroup groupOf(Spot s);
bool isTracker(Spot s);

enum class Away : uint8_t { Unknown, No, Yes };  // a tracker that has not seen its owner for a while says so

struct Advert {  // a Bluetooth message as it came
  uint8_t n = 0, data[31] = {};
};

struct WifiFacts {
  uint8_t ways = 0;          // the kinds of Wi-Fi it speaks: 1 b, 2 g, 4 n, 8 ax
  bool wide = false, wps = false, aes = false;
  char country[3] = "";
  uint32_t makers[4] = {};   // the first three bytes of the makers in its messages: of the chip, or of the network
  char model[33] = "";       // some say this about themselves
};

struct Sight {
  Spot kind = Spot::Bluetooth;
  Away away = Away::Unknown;
  uint8_t mac[6] = {};       // the first byte is the one written first
  bool lasting = false;      // the address belongs to this device for ever. Otherwise it changes now and then
  int8_t rssi = -127;        // dBm
  uint8_t channel = 0;       // Wi-Fi
  uint8_t lock = 0;          // Wi-Fi: see lockName()
  char name[33] = "";
  char label[33] = "";       // what kind of device, as far as its messages say so
  uint16_t company = kNoCompany;  // Bluetooth: who made it, as it says itself
  uint8_t network[6] = {};   // a device on Wi-Fi: the address of the router it talks to
  Advert advert;             // Bluetooth
  WifiFacts wifi;
  static constexpr uint16_t kNoCompany = 0xFFFF;
};
const char* lockName(uint8_t lock);

// What a Bluetooth advertisement says. False: broken.
bool readAdvert(const uint8_t* data, size_t n, Sight& s);
// A drone in a Wi-Fi beacon. data: what comes after the maker and the type of the element.
bool readDroneBeacon(const uint8_t* data, size_t n, Sight& s);
void addMaker(Sight& s);  // from the address and the name of a network, when those say more than is known

const char* makerOf(const uint8_t mac[6]);        // "" when it is not in the list
const char* makerOf(uint32_t firstThree);         // of a number inside a message
const char* companyName(uint16_t company);        // the numbers of Bluetooth
const char* makerOf(const Sight& s);              // the best of both

struct Fact {
  const char* what;                               // "" for a sentence
  std::string says;
};

struct Found : Sight {
  uint32_t first = 0, last = 0;  // plat::ms()
  uint32_t logged = 0;           // 0: not yet
  float level = -100;            // the signal, smoothed
  uint32_t times = 0;            // heard
  int8_t best = -127;            // the strongest
  Advert seen[3];                // the last of each kind of message. Some take turns
  uint32_t seenAt[3] = {};
  bool worthLogging() const;     // not the nameless addresses that change every quarter of an hour, which are people's phones
};

// All that can be said about it, for people. network: the name of the one it is on, when that is known.
std::vector<Fact> explain(const Found& f, uint32_t now, const std::string& network);

class Spotter {
 public:
  static constexpr size_t kMost = 400;
  static constexpr uint32_t kHereMs = 45000, kWifiHereMs = 90000;  // not heard for longer: gone
  static constexpr uint32_t kLogMs = 5 * 60 * 1000;                // the same thing comes back in the log after this

  // From any task.
  void heard(const Sight& s, uint32_t now);
  std::vector<Found> here(uint32_t now) const;      // strongest first
  bool find(const uint8_t mac[6], Found& out) const;
  void each(const std::function<void(const Found&)>& to) const;  // under a lock, so it has to be quick
  void clear();
  std::function<void(const Found&)> log = [](const Found&) {};  // under a lock, so it has to be quick

 private:
  mutable std::mutex mutex_;
  std::vector<Found> all_;
};

enum class ScanState : uint8_t { Off, Starting, On, Paused, Failed };

// The radio, the log and the USB drive, for the page.
class ScanLink {
 public:
  virtual ~ScanLink() = default;
  virtual void want(bool on) = 0;
  virtual ScanState state() const = 0;
  virtual bool wifi() const = 0;                    // Wi-Fi is looked at too, not only Bluetooth
  virtual std::string why() const { return ""; }
  virtual void follow(const Found* f) = 0;          // measure this one more often, nullptr: none
  virtual size_t logged() = 0;                      // sightings in the log
  virtual size_t logRoom() = 0;                     // as many fit in it
  virtual void clearLog() = 0;
  virtual void usbDrive() = 0;                      // the next start is as a USB drive with the log on it
};
