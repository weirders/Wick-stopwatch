// Runs the StopWatch screens on a PC, driven by a script on standard input:
//   shot NAME | tap X Y | hold X Y | drag X1 Y1 X2 Y2 [MS] | page N | next | both MS | flip N | item | act | replay FILE | onpage N | talk FILE.pcm | wait MS | turn FROM TO | speak MS | timer N SECONDS STATE | blade DEGREES [MS] | pc on|off|fail | press left|right MS | presenting 0|1
//   expect ENTITY STATE | select AGENT TITLE | heard TEXT | ask TEXT | chat TEXT | net login URL | net ready | report LINE|LINE
#include <math.h>
#include <stdio.h>

#include <atomic>
#include <fstream>
#include <iostream>
#include <arpa/inet.h>
#include <map>
#include <sstream>
#include <sys/socket.h>
#include <unistd.h>
#include <thread>
#include <utility>

#include "bridge_client.h"
#include "hermes_client.h"
#include "ui.h"
#include "platform.h"
#include "touch_filter.h"
#include "updater.h"

static void savePng(M5Canvas& c, const std::string& path) {
  // Black outside the round glass, like the real thing.
  for (int y = 0; y < kScreen; y++)
    for (int x = 0; x < kScreen; x++)
      if (hypot(x - 232.5, y - 232.5) > 233) c.drawPixel(x, y, 0x18E3);
  size_t n = 0;
  void* p = c.createPng(&n, 0, 0, kScreen, kScreen);
  std::ofstream(path, std::ios::binary).write((char*)p, n);
  free(p);
}

int main(int argc, char** argv) {
  if (argc < 3) return fprintf(stderr, "usage: sim config.json output-folder < script\n"), 2;
  std::ifstream f(argv[1]);
  std::stringstream ss;
  ss << f.rdbuf();
  static Config cfg;
  std::string err = cfg.fromJson(ss.str());
  if (!err.empty()) return fprintf(stderr, "config: %s\n", err.c_str()), 2;
  static Model model;
  static HaClient ha(model, cfg);
  static MapView map(cfg.tileUrl);
  static AgentHub agents(model);
  static HermesClient hermes(agents, cfg);
  static BridgeClient bridge(agents, cfg);
  if (cfg.hasHermes()) agents.add(Agent::Hermes, hermes);
  if (cfg.hasBridge()) agents.add(Agent::Claude, bridge);
  static struct : PcLink {
    PcState now = PcState::Off;
    void want(bool on) override { now = on ? now == PcState::Off ? PcState::Looking : now : PcState::Off; }
    void pair(bool on) override { if (now != PcState::Off) now = on ? PcState::Pairing : PcState::Looking; }
    PcState state() const override { return now; }
    std::string why() const override { return "Memory: 41 KB free, 17 in one piece"; }
    bool send(const char* kind, int a, int b) {
      if (now != PcState::Connected) return false;
      printf("     to the PC: %s %d %d\n", kind, a, b);
      return true;
    }
    bool press(KeyPress k) override { return send("key", k.mods, k.code); }
    bool media(uint16_t usage) override { return send("media", usage, 0); }
  } pc;
  static struct : VoiceBox {
    State now = State::Idle;
    int place = 0, kept = -1;
    uint32_t since = 0;
    void go(State s, int p) { now = s, place = p, since = plat::ms(); }
    void record(int p, uint32_t back) override { printf("     records message %d, %s\n", p, back ? "button" : "tap"), go(State::Recording, p); }
    void stopRecording(uint32_t) override { printf("     message %d kept\n", place), kept = place, now = State::Idle; }
    void play(int p) override { printf("     plays message %d\n", p), go(State::Playing, p); }
    void ring(int p, bool m) override { printf("     rings %d, %s\n", p, m ? "message" : "chime"), go(State::Ringing, p); }
    void cancel() override { now = State::Idle; }
    void volume(int p) override { printf("     volume %d\n", p); }
    void sample() override { printf("     chimes once\n"); }
    void hush() override { if (now == State::Playing || now == State::Ringing) printf("     hush\n"), now = State::Idle; }
    State state() const override { return now == State::Playing && plat::ms() - since > 1500 ? State::Idle : now; }
    uint32_t length() const override { return plat::ms() - since; }
    int level() const override { return 60; }
    int saved() override { return std::exchange(kept, -1); }
    bool failed() override { return false; }
  } voice;
  static Spotter spotter;
  static struct : ScanLink {
    ScanState now = ScanState::Off;
    bool both = true;
    size_t kept = 1234;
    void want(bool on) override { now = on ? ScanState::On : ScanState::Off, printf("     looks around: %d\n", on); }
    ScanState state() const override { return now; }
    bool wifi() const override { return both; }
    std::string why() const override { return "Memory: 41 KB free, 17 in one piece"; }
    void follow(const Found* f) override { printf("     follows %s\n", f ? f->name : "nothing"); }
    size_t logged() override { return kept; }
    size_t logRoom() override { return 76000; }
    void clearLog() override { kept = 0, printf("     log cleared\n"); }
    void usbDrive() override { printf("     becomes a USB drive\n"); }
  } scan;
  // Networks that are there: name, signal, lock and password. Joining and looking takes a moment.
  struct Air { int dbm; int lock; std::string password; };
  static std::map<std::string, Air> air = {{"Thuis", {-55, 1, "thuiswachtwoord"}}};
  static struct : WifiRadio {
    uint32_t scanAt = 0, joinAt = 0;
    int result = 0;
    bool scan() override { return scanAt = plat::ms() + 300, true; }
    bool connect(const std::string& name, const std::string& password) override {
      auto a = air.find(name);
      result = a == air.end() ? 201 : a->second.lock && a->second.password != password ? 15 : 0;
      on = name;
      return joinAt = plat::ms() + 400, true;
    }
    void drop() override { joinAt = plat::ms() + 50, result = 8; }
    std::string on;
  } radio;
  static WifiJoiner joiner(radio);
  static auto wifiGoes = [] {
    const uint32_t now = plat::ms();
    if (radio.scanAt && now >= radio.scanAt) {
      radio.scanAt = 0;
      std::vector<WifiNet> seen;
      for (auto& [name, a] : air) seen.push_back({name, (int8_t)a.dbm, (WifiNet::Lock)a.lock});
      joiner.scanned(seen);
    }
    if (radio.joinAt && now >= radio.joinAt) {
      radio.joinAt = 0;
      if (radio.result) joiner.disconnected(radio.result);
      else joiner.connected();
    }
    joiner.step(now);
    WifiJoiner::Save s;
    if (joiner.takeSave(s)) printf("     keeps %d networks\n", s.count);
  };
  // A pretend network on this PC, see 127.0.0.x. Real servers can listen there.
  static struct : NetWorld {
    bool where(Place& p) override { return p = {inet_addr("127.0.0.77"), inet_addr("255.255.255.0"), inet_addr("127.0.0.1"), inet_addr("127.0.0.1"), {0x02, 1, 2, 3, 4, 5}}, true; }
    void ask(const uint32_t*, int) override {}
    bool answered(uint32_t ip, uint8_t mac[6]) override {
      static const std::map<int, std::vector<uint8_t>> there = {{1, {0x3C, 0xA6, 0x2F, 1, 2, 3}}, {2, {0xB8, 0x27, 0xEB, 1, 2, 3}}, {3, {0x00, 0x17, 0x88, 1, 2, 3}}, {34, {0x5E, 9, 9, 1, 2, 3}}, {35, {0x24, 0x0A, 0xC4, 9, 9, 9}}};
      auto i = there.find(ntohl(ip) & 255);
      return i != there.end() && (std::copy(i->second.begin(), i->second.end(), mac), true);
    }
  } world;
  static NetScan netScan(world);
  static Ui ui(model, ha, agents, map, pc, voice, spotter, scan, joiner, netScan, cfg);
  joiner.begin("Thuis", "thuiswachtwoord", nullptr);
  joiner.pause(false);
  if (!ui.begin()) return fprintf(stderr, "no memory for the screen\n"), 2;
  model.net = NetState::Ready;
  // SIM_UPDATE_KEY=64 hex digits: takes new firmware like the watch does, and keeps it in the output folder.
  static Updater updater;
  static std::string refuse;
  static Updater::Machine machine{"0123456789abcdef", [] { return std::string("127.0.0.1"); }, [] { return refuse; }, [] {}};
  static struct : Updater::Store {
    std::string path, data;
    bool begin(size_t, std::string&) override { return data.clear(), true; }
    bool write(const uint8_t* d, size_t n, std::string&) override { return data.append((const char*)d, n), plat::sleepMs(60), true; }
    bool finish(std::string& why) override {
      if (data[0] != (char)0xE9) return why = "that is no firmware for this watch", false;
      std::ofstream(path, std::ios::binary) << data;
      static const char* digits = "0123456789abcdef";
      std::string build;
      for (int i = 0; i < 8; i++) build += digits[(uint8_t)data[176 + i] >> 4], build += digits[data[176 + i] & 15];
      machine.build = build;
      return true;
    }
    void abort() override { printf("     update stopped\n"); }
  } store;
  store.path = std::string(argv[2]) + "/received.bin";
  ui.updater = &updater;
  if (const char* k = getenv("SIM_UPDATE_KEY")) {
    Updater::Key key;
    for (size_t i = 0; i < key.size(); i++) key[i] = strtoul(std::string(k + 2 * i, 2).c_str(), nullptr, 16);
    updater.setKey(key);
    std::thread([] { updater.run([] { return true; }, store, machine); }).detach();
  }
  std::thread([] { ha.run([] { return true; }); }).detach();
  if (cfg.hasHermes()) {
    std::thread([] { hermes.run([] { return true; }); }).detach();
    std::thread([] { hermes.runHttp(); }).detach();
  }
  if (cfg.hasBridge()) std::thread([] { bridge.run([] { return true; }); }).detach();
  std::thread([] { map.run([] { return true; }); }).detach();
  DeviceStatus d;
  d.battery = 82, d.plugged = true, d.clockValid = true, d.hour = 21, d.minute = 47, d.weekday = 3, d.day = 23, d.month = 12;
  setenv("TZ", cfg.timezone.c_str(), 1);
  tzset();
  if (getenv("SIM_NOW")) {  // the real time instead of a fixed one
    time_t t = time(nullptr);
    tm l;
    localtime_r(&t, &l);
    d.hour = l.tm_hour, d.minute = l.tm_min, d.weekday = l.tm_wday, d.day = l.tm_mday, d.month = l.tm_mon + 1;
  }
  ui.setDevice(d);
  ui.restart = [] { printf("     restarts\n"); };
  ui.wake = [] { printf("     wakes the screen\n"); };
  ui.buzz = [](int ms) { if (!ui.quiet()) printf("     buzz %d\n", ms); };
  ui.note = [](const char* what) { printf("     gesture: %s\n", what); };

  // What the motion sensor feels: how the watch lies, and a machine.
  static Vec3 up{0, 0, 1};
  static float turnRate = 0, machineHz = 0, machineSpeed = 0;
  static auto feelMotion = [] {
    static uint32_t last = plat::ms();
    static double t = 0;
    const uint32_t now = plat::ms();
    auto noise = [](float a) { return a * (rand() / (float)RAND_MAX - 0.5f); };
    for (; last + 10 <= now; last += 10) {
      if (ui.level.active()) ui.level.feed({up.x + 0.015f + noise(.004f), up.y - 0.01f + noise(.004f), up.z + noise(.004f)}, turnRate, 0.01f);
      int16_t v[48];
      const double push = machineSpeed * sqrt(2) * 2 * M_PI * machineHz / 9806.65;
      for (int i = 0; i < 16; i++, t += 1 / 1600.0) {
        const double a = push * sin(2 * M_PI * machineHz * t) + push * .3 * sin(4 * M_PI * machineHz * t);
        v[3 * i] = lrint((a + noise(.01f)) * 4096), v[3 * i + 1] = lrint(noise(.01f) * 4096), v[3 * i + 2] = lrint((1 + noise(.01f)) * 4096);
      }
      ui.shake.feed(v, 16, 1 / 4096.0f, last * 1000);
    }
  };

  ui.version = "Dec 27 08:30";
  ui.safariChanged = [] { printf("     keeps %d monsters\n", ui.safari.count()); };
  int failures = 0;
  auto run = [&](int ms) {
    uint32_t t = plat::ms();
    do {
      wifiGoes();
      feelMotion();
      if (ui.app) ui.serveApp();
      if (ui.update()) ui.showApp();
      plat::sleepMs(10);
    } while (plat::ms() - t < (uint32_t)ms);
  };
  auto stateOf = [&](const std::string& id) {
    std::lock_guard<std::mutex> l(model.mutex);
    for (auto* v : {&model.controls, &model.trackers})
      for (auto& e : *v)
        if (e.id == id) return e.state;
    return std::string("(missing)");
  };
  // The radio of the web app: whoever connects to SIM_APP_PORT, two bytes with the length in front of every packet.
  static struct : AppRadio {
    std::atomic<int> fd{-1};
    std::atomic<bool> on{false};
    AppLink* link = nullptr;
    void want(bool yes) override { on = yes, printf("     web app link: %d\n", yes); }
    State state() const override { return !on ? State::Off : fd >= 0 ? State::Connected : State::Waiting; }
    size_t packet() const override { return on && fd >= 0 ? 244 : 0; }
    bool send(const uint8_t* d, size_t n) override {
      std::string p{(char)(n >> 8), (char)n};
      p.append((const char*)d, n);
      return ::send(fd, p.data(), p.size(), MSG_NOSIGNAL) == (ssize_t)p.size();
    }
    void drop() override { printf("     web app sent away\n"), shutdown(fd, SHUT_RDWR); }
    void listen(int port) {
      const int s = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
      setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
      sockaddr_in a{};
      a.sin_family = AF_INET, a.sin_port = htons(port), a.sin_addr.s_addr = inet_addr("127.0.0.1");
      if (bind(s, (sockaddr*)&a, sizeof a) || ::listen(s, 1)) return perror("web app");
      for (;;) {
        const int c = accept(s, nullptr, nullptr);
        if (!on) {
          ::close(c);
          continue;
        }
        fd = c;
        link->opened();
        uint8_t h[2], b[600];
        while (recv(c, h, 2, MSG_WAITALL) == 2) {
          const size_t n = h[0] << 8 | h[1];
          if (n > sizeof b || recv(c, b, n, MSG_WAITALL) != (ssize_t)n) break;
          link->feed(b, n);
        }
        fd = -1;
        ::close(c);
        link->closed();
      }
    }
  } appRadio;
  static AppLink appLink(appRadio);
  appRadio.link = &appLink;
  ui.app = &appLink;
  ui.appWanted = [](bool on) { appRadio.want(on); };
  ui.freeMemory = [] { return std::string("pc"); };
  std::thread([] { appLink.run(); }).detach();
  if (const char* p = getenv("SIM_APP_PORT")) std::thread([p] { appRadio.listen(atoi(p)); }).detach();

  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream in(line);
    std::string cmd;
    if (!(in >> cmd) || cmd[0] == '#') continue;
    int a = 0, b = 0, c = 0, e = 0;
    if (cmd == "shot") {
      std::string name;
      in >> name;
      run(150);
      savePng(ui.canvas(), std::string(argv[2]) + "/" + name + ".png");
    } else if (cmd == "wait") {
      in >> a;
      run(a);
    } else if (cmd == "touchdown" || cmd == "touchup") {
      if (cmd == "touchdown") in >> a >> b;
      ui.touch(cmd == "touchdown", a, b, plat::ms());
      run(60);
    } else if (cmd == "tap" || cmd == "hold") {
      in >> a >> b;
      ui.touch(true, a, b, plat::ms());
      run(cmd == "tap" ? 60 : 700);
      ui.touch(false, a, b, plat::ms());
      run(60);
    } else if (cmd == "drag") {
      int ms = 180;
      in >> a >> b >> c >> e >> ms;
      for (int i = 0; i <= 12; i++) {
        ui.touch(true, a + (c - a) * i / 12, b + (e - b) * i / 12, plat::ms());
        run(ms / 12);
      }
      ui.touch(false, c, e, plat::ms());
      run(60);
    } else if (cmd == "stroke") {  // stroke X Y: back and forth over that point
      in >> a >> b;
      for (int i = 0; i < 60; i++) ui.touch(true, a + (int)(40 * sin(i / 5.0)), b, plat::ms()), run(20);
      ui.touch(false, a, b, plat::ms());
      run(60);
    } else if (cmd == "page") {
      in >> a;
      ui.setPage(a);
    } else if (cmd == "next") {
      ui.nextPage(plat::ms());
      run(400);
    } else if (cmd == "both") {  // holds the two buttons that long
      in >> a;
      const uint32_t t = plat::ms();
      while (plat::ms() - t < (uint32_t)a) ui.holdBoth(plat::ms() - t + 1), run(20);
      if (in >> line) savePng(ui.canvas(), std::string(argv[2]) + "/" + line + ".png");
      ui.holdBoth(0);
      run(100);
    } else if (cmd == "onpage") {
      in >> a;
      printf("%s page %d, wanted %d\n", ui.page() == a ? "ok  " : "FAIL", ui.page(), a);
      failures += ui.page() != a;
    } else if (cmd == "replay") {  // a file from "setup.py touch"
      std::string file;
      in >> file;
      std::ifstream log(file);
      TouchFilter filter;
      uint32_t t0 = 0, start = plat::ms(), at;
      bool seen = false;
      auto feed = [&](uint32_t ms) {
        filter.feed(ms, seen, a, b, [](bool on, int x, int y, uint32_t when) { ui.touch(on, x, y, when); });
      };
      auto until = [&](uint32_t ms) {
        while (plat::ms() - start < ms) {
          run(1);
          if (!seen) feed(plat::ms());
        }
      };
      std::string what;
      while (std::getline(log, line)) {
        std::istringstream l(line);
        if (!(l >> at >> what >> c >> e) || (what != "at" && what != "gone")) continue;
        if (!t0) t0 = at;
        until(at - t0);
        seen = what == "at", a = c, b = e;
        feed(at - t0 + start);
      }
      seen = false;
      until(plat::ms() - start + 100);
    } else if (cmd == "item") {
      ui.nextItem(plat::ms());
    } else if (cmd == "spot") {  // spot KIND DBM AWAY NAME: heard once. KIND as in spotter.h, the last byte of the address follows the name
      Sight s;
      std::string name;
      in >> a >> b >> c;
      std::getline(in >> std::ws, name);
      s.kind = (Spot)a, s.rssi = b, s.away = (Away)c, s.lasting = true;
      for (char ch : name) s.mac[5] = s.mac[5] * 31 + ch, s.mac[4] += ch;
      if (name.empty()) s.mac[5] = a, s.mac[4] = -b;
      snprintf(s.name, sizeof s.name, "%s", name.c_str());
      if (s.kind == Spot::Wifi) s.channel = 1 + s.mac[5] % 13, s.lock = 4;
      spotter.heard(s, plat::ms());
    } else if (cmd == "advert" || cmd == "station" || cmd == "wifinet") {  // advert DBM MAC FIXED HEX, station DBM MAC ROUTER, wifinet DBM MAC NAME
      std::string mac, rest;
      in >> b >> mac;
      auto bytes = [](std::string h, uint8_t* to, size_t most) {
        std::erase(h, ':');
        size_t n = 0;
        for (; n < most && 2 * n + 1 < h.size(); n++) to[n] = std::stoi(h.substr(2 * n, 2), nullptr, 16);
        return n;
      };
      Sight s;
      bytes(mac, s.mac, 6);
      s.rssi = b;
      if (cmd == "advert") {
        in >> a >> rest;
        uint8_t d[31];
        s.lasting = a;
        if (!readAdvert(d, bytes(rest, d, 31), s)) printf("     broken\n");
      } else {
        std::getline(in >> std::ws, rest);
        s.lasting = !(s.mac[0] & 2), s.channel = 6;
        if (cmd == "station") s.kind = Spot::Station, bytes(rest, s.network, 6);
        else s.kind = Spot::Wifi, s.lock = 4, s.wifi.ways = 15, s.wifi.wps = true, s.wifi.country[0] = 'N', s.wifi.country[1] = 'L', s.wifi.makers[0] = 0x00904C, snprintf(s.name, sizeof s.name, "%s", rest.c_str());
      }
      addMaker(s);
      spotter.heard(s, plat::ms());
    } else if (cmd == "air") {  // air DBM LOCK PASSWORD NAME, 0 dBm: gone
      std::string pass, name;
      in >> a >> b >> pass;
      std::getline(in >> std::ws, name);
      if (a) air[name] = {a, b, pass};
      else {
        air.erase(name);
        if (joiner.current() == name) joiner.disconnected(200);
      }
    } else if (cmd == "type") {  // on the keyboard
      std::string what;
      in >> what;
      for (char ch : what) {
        auto press = [&](char c) {
          const auto [kx, ky] = ui.keyPlace(c);
          if (kx < 0) return false;
          ui.touch(true, kx, ky, plat::ms()), run(30), ui.touch(false, kx, ky, plat::ms()), run(30);
          return true;
        };
        bool ok = press(ch);
        for (char other : {Ui::kShift, Ui::kSwap, Ui::kShift, Ui::kSwap})
          if (!ok) press(other), ok = press(ch);
        if (!ok) printf("FAIL no key for %c\n", ch), failures++;
      }
    } else if (cmd == "onwifi") {
      std::string name;
      std::getline(in >> std::ws, name);
      const bool ok = joiner.current() == name;
      printf("%s on wifi '%s'\n", ok ? "ok  " : "FAIL", joiner.current().c_str());
      failures += !ok;
    } else if (cmd == "scan") {  // on, start, pause, fail, or ble for no Wi-Fi
      std::string what;
      in >> what;
      scan.both = what != "ble";
      scan.now = what == "fail" ? ScanState::Failed : what == "start" ? ScanState::Starting : what == "pause" ? ScanState::Paused : ScanState::On;
    } else if (cmd == "scanning") {
      in >> a;
      printf("%s scanning %d\n", ui.scanning() == !!a ? "ok  " : "FAIL", ui.scanning());
      failures += ui.scanning() != !!a;
    } else if (cmd == "pc") {
      std::string what;
      in >> what;
      pc.now = what == "on" ? PcState::Connected : what == "fail" ? PcState::Failed : what == "start" ? PcState::Starting : PcState::Looking;
    } else if (cmd == "press") {  // a button while presenting
      std::string which;
      in >> which >> a;
      ui.presentButton(which == "left", true, plat::ms());
      run(a);
      ui.presentButton(which == "left", false, plat::ms());
    } else if (cmd == "presenting") {
      in >> a;
      printf("%s presenting %d\n", ui.presenting() == !!a ? "ok  " : "FAIL", ui.presenting());
      failures += ui.presenting() != !!a;
    } else if (cmd == "blade") {  // turns the knife to that angle and keeps it there, while the stroke goes back and forth
      static float angle = 0;
      float to = 0, from = angle;
      int ms = 1500;
      in >> to >> ms;
      const float turn = (to - from) / 0.5f;  // degrees per second, in the first half second
      for (int i = 0; i < ms / 10; i++) {
        if (i < 50) angle = from + turn * (i + 1) / 100;
        const float r = angle * (float)M_PI / 180, push = to > 0 ? 0.25f * sinf(i / 16.0f) : 0;
        ui.knife.feed({0, sinf(r) + push * cosf(r), cosf(r) - push * sinf(r)}, {i < 50 ? turn : 0, 0, 0}, 0.01f);
        run(10);
      }
      angle = to;
    } else if (cmd == "speak") {  // holds the left button that long, on a timer
      in >> a;
      ui.talkStart(plat::ms());
      run(a);
      ui.speakStop(plat::ms());
    } else if (cmd == "turn") {  // turn FROM TO: a finger along the edge, in degrees, 0 is the top
      in >> a >> b;
      auto at = [&](float deg, bool on) {
        const float r = (deg - 90) * (float)M_PI / 180;
        ui.touch(on, 233 + (int)(200 * cosf(r)), 233 + (int)(200 * sinf(r)), plat::ms());
      };
      for (int i = 0; i <= 40; i++) at(a + (b - a) * i / 40.0f, true), run(10);
      at(b, false);
      run(60);
    } else if (cmd == "timer") {  // timer N SECONDS STATE: how it is set, and 0 idle, 1 running, 2 paused, 3 ringing, -1 not there
      in >> a >> b >> c;
      const auto& t = ui.timers.at(a);
      const int state = t.used ? (int)t.state : -1;
      const bool ok = state == c && (!t.used || (int)t.seconds == b);
      printf("%s timer %d: %u s, state %d\n", ok ? "ok  " : "FAIL", a, (unsigned)t.seconds, state);
      failures += !ok;
    } else if (cmd == "alarm") {  // alarm N HOUR MINUTE DAYS STATE: how it is set, and 0 off, 1 on, 2 snoozes, 3 rings, -1 not there
      int state = 0;
      in >> a >> b >> c >> e >> state;
      const auto& l = ui.alarms.at(a);
      const int is = !l.used ? -1 : l.since ? 3 : l.again ? 2 : l.on;
      const bool ok = is == state && (!l.used || (l.hour == b && l.minute == c && l.days == e));
      printf("%s alarm %d: %d:%02d days %d, state %d\n", ok ? "ok  " : "FAIL", a, l.hour, l.minute, l.days, is);
      failures += !ok;
    } else if (cmd == "alarmsoon") {  // alarmsoon N SECONDS: rings then
      in >> a >> b;
      Alarms::Save k;
      ui.alarms.save(k);
      k.alarm[a].used = true, k.alarm[a].again = time(nullptr) + b;
      ui.alarms.restore(k);
    } else if (cmd == "appt") {  // appt SECONDS TITLE|PLACE: starts then. The calendar is known. appt off: it is not
      std::string t;
      in >> a;
      std::getline(in >> std::ws, t);
      std::lock_guard<std::mutex> l(model.mutex);
      model.calendarLoaded = true, model.calendars = 1;
      Appointment p;
      p.start = time(nullptr) + a, p.end = p.start + 3600;
      p.title = t.substr(0, t.find('|')), p.place = t.find('|') < t.size() ? t.substr(t.find('|') + 1) : "";
      model.appointments.push_back(p);
      sortAppointments(model.appointments);
      model.changed();
    } else if (cmd == "asleep") {  // like full sleep: the calendar is gone, but the next appointments were kept
      Reminder::Save k;
      ui.keepReminder(k);
      ui.reminder = {};
      ui.reminder.restore(k);
      std::lock_guard<std::mutex> l(model.mutex);
      model.appointments.clear(), model.calendarLoaded = false;
    } else if (cmd == "wakes") {  // wakes FROM TO: seconds until something needs the watch
      in >> a >> b;
      const int64_t w = ui.wakeIn();
      const bool ok = a < 0 ? w < 0 : w >= a * 1000 && w <= b * 1000;
      printf("%s wakes in %lld ms\n", ok ? "ok  " : "FAIL", (long long)w);
      failures += !ok;
    } else if (cmd == "hush") {
      ui.hushRinging();
    } else if (cmd == "row") {  // row ORDER: of the pages
      in >> line;
      printf("%s row %s\n", ui.row.save() == line ? "ok  " : "FAIL", ui.row.save().c_str());
      failures += ui.row.save() != line;
    } else if (cmd == "act") {
      ui.activate(plat::ms());
    } else if (cmd == "talk") {
      std::string file;
      in >> file;
      std::ifstream pcm(file, std::ios::binary);
      ui.talkStart(plat::ms());
      std::vector<int16_t> buf(512);
      while (pcm.read((char*)buf.data(), buf.size() * 2)) {
        agents.pushAudio(buf.data(), buf.size());
        ui.setMicLevel(55);
        run(32);
      }
      savePng(ui.canvas(), std::string(argv[2]) + "/listening.png");
      ui.talkStop();
    } else if (cmd == "expect") {
      std::string id, want, got;
      in >> id >> want;
      for (int i = 0; i < 50 && (got = stateOf(id)) != want; i++) run(100);
      printf("%s %s is %s%s\n", got == want ? "ok  " : "FAIL", id.c_str(), got.c_str(),
             got == want ? "" : (", wanted " + want).c_str());
      failures += got != want;
    } else if (cmd == "chat" || cmd == "heard" || cmd == "ask" || cmd == "select") {
      std::string want, got;
      std::getline(in >> std::ws, want);
      bool ok = false;
      for (int i = 0; i < 120 && !ok; i++) {
        std::string id;
        {
          std::lock_guard<std::mutex> l(model.mutex);
          bool any = model.chat < (int)model.chats.size();
          if (cmd == "chat") {  // the last line, once the agent is ready
            got = model.lines.empty() ? "" : model.lines.back().text;
            ok = any && !model.chats[model.chat].busy && got.find(want) != std::string::npos;
          } else if (cmd == "heard") {
            got = model.heard;
            ok = model.talk == Talk::Review && got.find(want) != std::string::npos;
          } else if (cmd == "ask") {
            got = model.asks.empty() ? "(none)" : model.asks[0].text;
            ok = got.find(want) != std::string::npos;
          } else {  // "Agent title": press the left button until that chat is open
            got = any ? model.chats[model.chat].agent + " " + model.chats[model.chat].title : "";
            ok = got.find(want) == 0;
          }
        }
        if (!ok) {
          if (cmd == "select") ui.setPage(Ui::Agents), ui.nextItem(plat::ms());
          run(100);
        }
      }
      printf("%s %s: %s\n", ok ? "ok  " : "FAIL", cmd.c_str(), got.c_str());
      failures += !ok;
    } else if (cmd == "rain") {  // rain FROM UNTIL [snow], in hours from now. rain: what Home Assistant said
      std::string kind;
      const int64_t t = time(nullptr) / 3600 * 3600;
      std::lock_guard<std::mutex> l(model.mutex);
      if (in >> a >> b) {
        in >> kind;
        model.weather.clear();
        for (int i = 0; i < 12; i++) model.weather.push_back({t + i * 3600, i >= a && i < b, kind == "snow"});
      }
      const RainOutlook r = rainOutlook(model.weather, time(nullptr));
      printf("     weather: %d hours, rain in %d to %d minutes\n", (int)model.weather.size(), r.from ? (int)(r.from - time(nullptr)) / 60 : -1, r.until ? (int)(r.until - time(nullptr)) / 60 : -1);
    } else if (cmd == "dark") {  // dark MS: the screen is off for so long
      in >> a;
      for (const uint32_t t = plat::ms(); plat::ms() - t < (uint32_t)a;) ui.inTheDark(), plat::sleepMs(40);
    } else if (cmd == "red") {
      ui.redPressed();
    } else if (cmd == "monsters") {  // monsters COUNT: that many are in the collection already
      in >> a;
      Safari::Save k;
      for (int i = 0; i < a; i++) k.first[i] = 1766500000, k.times[i] = 1 + i % 4;
      ui.safari.load(k);
    } else if (cmd == "lies") {  // lies RIGHT BOTTOM [stands]: degrees that these are too high. Standing: BOTTOM is how far it leans back
      float x = 0, y = 0;
      std::string how;
      in >> x >> y >> how;
      x *= M_PI / 180, y *= M_PI / 180;
      if (how == "stands") up = {0, -cosf(y), sinf(y)};
      else up = Vec3{tanf(x), tanf(y), 1} * (1 / sqrtf(1 + tanf(x) * tanf(x) + tanf(y) * tanf(y)));
    } else if (cmd == "turns") {  // turns DEGREES, in a second
      in >> turnRate;
      run(1000);
      turnRate = 0;
    } else if (cmd == "machine") {  // machine HZ SPEED: shakes with so many mm/s
      in >> machineHz >> machineSpeed;
    } else if (cmd == "since") {  // since ENTITY MINUTES: it is like this for so long
      std::string id;
      in >> id >> a;
      std::lock_guard<std::mutex> l(model.mutex);
      for (auto& x : model.controls)
        if (x.id == id) x.since = time(nullptr) - a * 60;
    } else if (cmd == "refuse") {  // refuse [WHY]: no update now
      refuse.clear();
      std::getline(in >> std::ws, refuse);
    } else if (cmd == "restarted") {  // restarted ok|back: after an update
      std::string how;
      in >> how;
      updater.close();
      if (how == "ok") ui.tell("I have a new version", "Everything you had is still here.", true);
      else ui.tell("Back to the old version", "The new one did not start well.", false);
    } else if (cmd == "covered") {  // covered 0|1
      in >> a;
      const bool ok = ui.covered() == (a != 0);
      printf("%s covered: %d\n", ok ? "ok  " : "FAIL", ui.covered());
      failures += !ok;
    } else if (cmd == "report") {  // report LINE|LINE
      std::string t;
      std::getline(in >> std::ws, t);
      for (char& ch : t)
        if (ch == '|') ch = '\n';
      std::lock_guard<std::mutex> l(model.mutex);
      model.report = t;
      model.changed();
    } else if (cmd == "net") {
      std::string what, url;
      in >> what >> url;
      std::lock_guard<std::mutex> l(model.mutex);
      model.net = what == "login" ? NetState::NeedsLogin : what == "none" ? NetState::NoConfig : NetState::Ready;
      model.loginUrl = url;
      model.changed();
    } else {
      fprintf(stderr, "unknown command: %s\n", cmd.c_str());
      failures++;
    }
    fflush(stdout);
  }
  printf("%d failures\n", failures);
  fflush(stdout);
  _Exit(failures ? 1 : 0);
}
