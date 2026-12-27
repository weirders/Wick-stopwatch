// Looks at the network that the watch is on: which devices are there, which of them have a web page, and on request which
// ports one device answers on. Only the 256 addresses around its own. The rest of it is plain sockets, so it also runs on a PC.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

// Addresses are in the order of the network, as inet_addr() gives them.
class NetWorld {  // what differs per machine
 public:
  virtual ~NetWorld() = default;
  struct Place { uint32_t ip = 0, mask = 0, router = 0, dns = 0; uint8_t mac[6] = {}; };
  virtual bool where(Place& p) = 0;                      // false: not on a network
  virtual void ask(const uint32_t* ips, int n) = 0;      // who has this address (ARP)?
  virtual bool answered(uint32_t ip, uint8_t mac[6]) = 0;
};

struct WebPage {
  int port = 0;
  bool secure = false;                // https: that is all the watch looks at
  int code = 0;                       // 200, 401...
  std::string title, server;
};

struct NetHost {
  uint32_t ip = 0;
  uint8_t mac[6] = {};
  bool self = false, router = false;
  bool looked = false;                // for web pages
  std::string name;
  std::vector<WebPage> web;
  std::vector<uint16_t> open;
  enum class Ports : uint8_t { None, Usual, All } scanned = Ports::None;  // up to where the ports were looked at
};

std::string ipText(uint32_t ip);
const char* portName(int port);       // "" when it is not known
bool webPort(int port);               // worth asking for a page
std::string pageAddress(const NetHost& h, const WebPage& w);

// Inside messages. For the tests too.
std::vector<uint8_t> nameQuestion(uint32_t ip, uint16_t id);             // DNS: who is this address?
std::string nameAnswer(const uint8_t* d, size_t n, uint32_t ip);         // the first part of the name, or ""
bool readPage(const std::string& answer, WebPage& w);                    // of a web server. False: it is none

class NetScan {
 public:
  enum class Step : uint8_t { Idle, NoNetwork, Devices, Pages, Done };
  explicit NetScan(NetWorld& world) : world_(world) {}

  // From the task of the screen.
  void start();                                   // the devices
  void scanPorts(uint32_t ip, bool all);
  void stop();
  Step step() const { return step_; }
  bool busy() const { return run_; }
  float progress() const { return progress_; }    // 0 to 1
  uint32_t portsOf() const { return portsOf_; }   // the device whose ports are looked at now, 0: none
  uint32_t version() const { return version_; }   // changes with every news
  std::vector<NetHost> hosts() const;             // by address
  bool host(uint32_t ip, NetHost& out) const;

 private:
  struct Try { int fd = -1; uint32_t ip = 0; int port = 0; uint32_t at = 0; };
  bool launch(std::function<void()> work);
  void findDevices();
  void findNames();
  void findPages();
  void portsOn(uint32_t ip, bool all);
  void tryAll(size_t n, const std::function<Try(size_t)>& what, int waitMs, const std::function<void(const Try&)>& open);
  WebPage fetch(uint32_t ip, int port);
  void change(uint32_t ip, const std::function<void(NetHost&)>& f);
  bool on() const { return run_ && !quit_; }

  NetWorld& world_;
  mutable std::mutex mutex_;
  std::vector<NetHost> hosts_;
  NetWorld::Place place_;
  std::atomic<Step> step_{Step::Idle};
  std::atomic<bool> run_{false}, quit_{false};
  std::atomic<float> progress_{0};
  std::atomic<uint32_t> portsOf_{0}, version_{0};
};
