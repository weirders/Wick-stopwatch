#include "net_scan.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>

#include "platform.h"

static constexpr int kAtOnce = 6;                 // connections, the watch has room for a few more
static constexpr int kAskAtOnce = 6;              // the list of neighbours of lwIP holds ten
static constexpr int kAnswerMs = 120, kLateMs = 320;  // sleeping phones answer late, so the second round waits longer
static constexpr int kWebWaitMs = 900, kPortWaitMs = 500, kPageMs = 2500;
static constexpr size_t kPageMost = 6000;         // the title is near the start

struct Known { uint16_t port; const char* name; };
static const Known kKnown[] = {  // in order
    {21, "FTP, files"}, {22, "SSH, remote login"}, {23, "Telnet, old remote login"}, {25, "Mail"}, {53, "DNS, names"}, {80, "Web page"}, {81, "Web page"}, {88, "Kerberos login"}, {110, "Mail"}, {111, "RPC"},
    {135, "Windows RPC"}, {139, "Windows files, old"}, {143, "Mail"}, {161, "SNMP"}, {389, "LDAP"}, {443, "Web page, secure"}, {445, "Windows files"}, {502, "Modbus"}, {515, "Printer"}, {548, "Apple files"}, {554, "Camera stream (RTSP)"}, {587, "Mail"},
    {631, "Printer (IPP)"}, {873, "rsync"}, {993, "Mail, secure"}, {1400, "Sonos"}, {1433, "SQL Server"}, {1880, "Node-RED"}, {1883, "MQTT"}, {1935, "Video (RTMP)"}, {2049, "NFS files"}, {2375, "Docker, open"}, {3000, "Web page"}, {3306, "MySQL"}, {3389, "Remote Desktop"},
    {3689, "iTunes"}, {4357, "HA observer"}, {5000, "Web page, NAS or AirPlay"}, {5001, "Web page, secure"}, {5060, "Phone calls (SIP)"}, {5353, "mDNS"}, {5432, "PostgreSQL"}, {5555, "Android debugging"}, {5900, "VNC, remote screen"}, {6053, "ESPHome"}, {6379, "Redis"}, {6668, "Tuya"},
    {7000, "AirPlay"}, {8000, "Web page"}, {8001, "Samsung TV"}, {8002, "Samsung TV"}, {8006, "Proxmox"}, {8008, "Chromecast"}, {8009, "Chromecast"}, {8080, "Web page"}, {8081, "Web page"}, {8096, "Jellyfin"}, {8123, "Home Assistant"}, {8443, "Web page, secure"}, {8883, "MQTT, secure"},
    {8888, "Web page"}, {9000, "Web page"}, {9090, "Web page"}, {9100, "Printer"}, {9119, "Hermes"}, {9999, "Kasa plug"}, {10000, "Webmin"}, {32400, "Plex"}, {49152, "UPnP"}, {62078, "iPhone or iPad"}};
static const uint16_t kWebPorts[] = {80, 443, 8080, 8123, 5000, 8443, 81, 3000, 8000, 8081, 8888, 9000};  // looked at on every device
static const uint16_t kWebToo[] = {1400, 1880, 4357, 5001, 8001, 8006, 8008, 8096, 9090, 9119, 10000, 32400};      // only when a scan finds them
static bool secureWeb(int port) { return port == 443 || port == 8443 || port == 5001 || port == 8006; }

const char* portName(int port) {
  const Known* k = std::lower_bound(std::begin(kKnown), std::end(kKnown), port, [](const Known& a, int p) { return a.port < p; });
  return k != std::end(kKnown) && k->port == port ? k->name : "";
}
bool webPort(int p) { return std::count(std::begin(kWebPorts), std::end(kWebPorts), p) || std::count(std::begin(kWebToo), std::end(kWebToo), p); }

std::string ipText(uint32_t ip) {
  const uint32_t v = ntohl(ip);
  char b[16];
  snprintf(b, sizeof b, "%u.%u.%u.%u", (unsigned)(v >> 24), (unsigned)(v >> 16 & 255), (unsigned)(v >> 8 & 255), (unsigned)(v & 255));
  return b;
}

std::string pageAddress(const NetHost& h, const WebPage& w) {
  std::string s = (w.secure ? "https://" : "http://") + ipText(h.ip);
  if (w.port != (w.secure ? 443 : 80)) s += ":" + std::to_string(w.port);
  return s;
}

// ---- Names -----------------------------------------------------------------------------------

std::vector<uint8_t> nameQuestion(uint32_t ip, uint16_t id) {
  std::vector<uint8_t> q = {(uint8_t)(id >> 8), (uint8_t)id, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0};
  auto label = [&](const std::string& s) { q.push_back(s.size()), q.insert(q.end(), s.begin(), s.end()); };
  const uint32_t v = ntohl(ip);
  for (int i = 0; i < 4; i++) label(std::to_string(v >> 8 * i & 255));
  label("in-addr"), label("arpa");
  q.insert(q.end(), {0, 0, 12, 0, 1});  // PTR, of the internet
  return q;
}

// Moves at behind the name. A name can end by pointing to an earlier one.
static bool readName(const uint8_t* d, size_t n, size_t& at, std::string& out) {
  size_t p = at;
  bool jumped = false;
  out.clear();
  for (int steps = 0; steps < 64; steps++) {
    if (p >= n) return false;
    const uint8_t len = d[p];
    if (!len) {
      if (!jumped) at = p + 1;
      return true;
    }
    if (len >= 0xC0) {
      if (p + 1 >= n) return false;
      if (!jumped) at = p + 2;
      jumped = true;
      p = (len & 63) << 8 | d[p + 1];
      continue;
    }
    if (len > 63 || p + 1 + len > n) return false;
    if (!out.empty()) out += '.';
    for (int i = 0; i < len; i++) out += d[p + 1 + i] < 32 || d[p + 1 + i] == 127 ? '?' : (char)d[p + 1 + i];
    if (out.size() > 255) return false;
    p += 1 + len;
  }
  return false;
}

std::string nameAnswer(const uint8_t* d, size_t n, uint32_t ip) {
  if (n < 12 || !(d[2] & 0x80) || d[3] & 15) return "";
  const int questions = d[4] << 8 | d[5], answers = d[6] << 8 | d[7];
  const uint32_t v = ntohl(ip);
  std::string want, name;
  for (int i = 0; i < 4; i++) want += std::to_string(v >> 8 * i & 255) + ".";
  want += "in-addr.arpa";
  size_t at = 12;
  for (int i = 0; i < questions; i++) {
    if (!readName(d, n, at, name)) return "";
    at += 4;
  }
  for (int i = 0; i < answers; i++) {
    if (!readName(d, n, at, name) || at + 10 > n) return "";
    const int type = d[at] << 8 | d[at + 1];
    const size_t size = d[at + 8] << 8 | d[at + 9];
    at += 10;
    if (at + size > n) return "";
    if (type == 12 && !strcasecmp(name.c_str(), want.c_str())) {
      size_t p = at;
      if (!readName(d, n, p, name)) return "";
      return name.substr(0, std::min<size_t>(name.find('.'), 40));
    }
    at += size;
  }
  return "";
}

// ---- Web pages -------------------------------------------------------------------------------

static size_t findText(const std::string& s, const char* what, size_t from, size_t to) {  // whatever the capitals
  const size_t m = strlen(what);
  for (size_t i = from; i + m <= std::min(to, s.size()); i++)
    if (!strncasecmp(s.c_str() + i, what, m)) return i;
  return std::string::npos;
}
static std::string tidy(const std::string& s, size_t most) {  // one line, without the codes of HTML
  static const struct { const char *code, *is; } codes[] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&#039;", "'"}, {"&nbsp;", " "}, {"&ndash;", "-"}, {"&mdash;", "-"}};
  std::string out;
  for (size_t i = 0; i < s.size() && out.size() < most; i++) {
    bool done = false;
    if (s[i] == '&')
      for (auto& c : codes)
        if (!s.compare(i, strlen(c.code), c.code)) {
          out += c.is, i += strlen(c.code) - 1, done = true;
          break;
        }
    if (done) continue;
    if ((uint8_t)s[i] <= 32) {
      if (!out.empty() && out.back() != ' ') out += ' ';
    } else if (s[i] != 127) {
      out += s[i];
    }
  }
  while (!out.empty() && ((out.back() & 0xC0) == 0x80 || (uint8_t)out.back() >= 0xC0) && out.size() >= most) out.pop_back();  // not half a letter
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

bool readPage(const std::string& a, WebPage& w) {
  if (a.compare(0, 5, "HTTP/") || a.size() < 12) return false;
  w.code = atoi(a.c_str() + 9);
  size_t body = a.find("\r\n\r\n");
  if (body == std::string::npos) body = a.size();
  if (size_t s = findText(a, "\r\nserver:", 0, body); s != std::string::npos) s += 9, w.server = tidy(a.substr(s, a.find("\r\n", s) - s), 40);
  if (size_t t = findText(a, "<title", body, a.size()); t != std::string::npos)
    if (t = a.find('>', t); t != std::string::npos)
      if (const size_t e = findText(a, "</title", t, a.size()); e != std::string::npos) w.title = tidy(a.substr(t + 1, e - t - 1), 60);
  return true;
}

// ---- The work --------------------------------------------------------------------------------

static int openSocket(int type) {
  const int fd = socket(AF_INET, type, 0);
  if (fd >= 0) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  return fd;
}
static sockaddr_in to(uint32_t ip, int port) {
  sockaddr_in a = {};
  a.sin_family = AF_INET, a.sin_addr.s_addr = ip, a.sin_port = htons(port);
  return a;
}

std::vector<NetHost> NetScan::hosts() const {
  std::lock_guard l(mutex_);
  return hosts_;
}
bool NetScan::host(uint32_t ip, NetHost& out) const {
  std::lock_guard l(mutex_);
  for (auto& h : hosts_)
    if (h.ip == ip) return out = h, true;
  return false;
}
void NetScan::change(uint32_t ip, const std::function<void(NetHost&)>& f) {
  std::lock_guard l(mutex_);
  for (auto& h : hosts_)
    if (h.ip == ip) f(h);
  version_++;
}

bool NetScan::launch(std::function<void()> work) {
  if (run_.exchange(true)) return false;
  quit_ = false;
  progress_ = 0;
  version_++;
  plat::spawn("net-scan", 8192, [this, work] {
    work();
    portsOf_ = 0;
    run_ = false;
    version_++;
  });
  return true;
}

void NetScan::stop() { quit_ = true; }

void NetScan::start() {
  launch([this] {
    step_ = Step::Devices;
    {
      std::lock_guard l(mutex_);
      hosts_.clear();
    }
    if (!world_.where(place_)) return void(step_ = Step::NoNetwork);
    findDevices();
    if (on()) findNames();
    step_ = Step::Pages;
    version_++;
    if (on()) findPages();
    step_ = Step::Done;
  });
}

void NetScan::scanPorts(uint32_t ip, bool all) {
  if (launch([this, ip, all] { portsOn(ip, all); })) portsOf_ = ip;
}

void NetScan::findDevices() {
  const uint32_t me = ntohl(place_.ip), mask = ntohl(place_.mask) | 0xFFFFFF00;  // of a large network only the part around the watch
  const uint32_t first = me & mask, last = first | ~mask;
  auto add = [&](uint32_t ip, const uint8_t mac[6]) {
    NetHost h;
    h.ip = ip;
    memcpy(h.mac, mac, 6);
    h.self = ip == place_.ip, h.router = ip == place_.router;
    std::lock_guard l(mutex_);
    hosts_.insert(std::upper_bound(hosts_.begin(), hosts_.end(), h, [](const NetHost& a, const NetHost& b) { return ntohl(a.ip) < ntohl(b.ip); }), h);
    version_++;
  };
  add(place_.ip, place_.mac);
  std::vector<uint32_t> left;
  for (uint32_t v = first + 1; v < last; v++)
    if (v != me) left.push_back(htonl(v));
  const float all = left.size() * 2;
  float done = 0;
  for (int round = 0; round < 2; round++) {
    std::vector<uint32_t> silent;
    for (size_t i = 0; i < left.size() && on(); i += kAskAtOnce) {
      const int n = std::min<size_t>(kAskAtOnce, left.size() - i);
      bool got[kAskAtOnce] = {};
      world_.ask(&left[i], n);
      int missing = n;
      for (int ms = 0; ms < (round ? kLateMs : kAnswerMs) && missing && on(); ms += 30) {
        plat::sleepMs(30);
        for (int k = 0; k < n; k++)
          if (uint8_t mac[6]; !got[k] && world_.answered(left[i + k], mac)) got[k] = true, missing--, add(left[i + k], mac);
      }
      for (int k = 0; k < n; k++)
        if (!got[k]) silent.push_back(left[i + k]);
      done += n;
      progress_ = done / all;
    }
    if (!round) done = all / 2;
    left = std::move(silent);
  }
}

// The router often knows how the devices call themselves, and many tell it when they are asked (mDNS).
void NetScan::findNames() {
  const int fd = openSocket(SOCK_DGRAM);
  if (fd < 0) return;
  const auto all = hosts();
  auto hear = [&](int ms) {
    for (const uint32_t t = plat::ms(); plat::ms() - t < (uint32_t)ms && on();) {
      fd_set r;
      FD_ZERO(&r);
      FD_SET(fd, &r);
      timeval w = {0, 20000};
      if (select(fd + 1, &r, nullptr, nullptr, &w) <= 0) continue;
      uint8_t d[512];
      sockaddr_in from = {};
      socklen_t size = sizeof from;
      const int n = recvfrom(fd, d, sizeof d, 0, (sockaddr*)&from, &size);
      if (n < 12) continue;
      const size_t i = d[0] << 8 | d[1];  // the number of the question is the place in the list
      const bool router = from.sin_addr.s_addr == place_.dns;
      for (size_t k = 0; k < all.size(); k++) {
        if (i ? k + 1 != i : from.sin_addr.s_addr != all[k].ip) continue;
        if (!router && from.sin_addr.s_addr != all[k].ip) continue;
        if (const std::string s = nameAnswer(d, n, all[k].ip); !s.empty()) change(all[k].ip, [&](NetHost& h) { if (h.name.empty()) h.name = s; });
      }
    }
  };
  for (int round = 0; round < 2 && on(); round++) {
    for (size_t i = 0; i < all.size() && on(); i++) {
      if (NetHost h; all[i].self || !host(all[i].ip, h) || !h.name.empty()) continue;
      const auto q = nameQuestion(all[i].ip, i + 1);
      for (const sockaddr_in& a : {to(place_.dns, 53), to(all[i].ip, 5353)})
        if (a.sin_addr.s_addr) sendto(fd, q.data(), q.size(), 0, (const sockaddr*)&a, sizeof a);
      hear(25);
    }
    hear(round ? 700 : 400);
  }
  close(fd);
}

// Connects to many, a few at the same time. open is called for the ones that answer.
void NetScan::tryAll(size_t n, const std::function<Try(size_t)>& what, int waitMs, const std::function<void(const Try&)>& open) {
  Try tries[kAtOnce];
  size_t next = 0, busy = 0;
  while ((next < n || busy) && on()) {
    for (auto& t : tries) {
      if (t.fd >= 0 || next >= n) continue;
      Try x = what(next);
      x.fd = openSocket(SOCK_STREAM);
      if (x.fd < 0) break;  // no room now: later
      next++;
      x.at = plat::ms();
      const sockaddr_in a = to(x.ip, x.port);
      if (!connect(x.fd, (const sockaddr*)&a, sizeof a)) {
        close(x.fd);
        open(x);
      } else if (errno != EINPROGRESS) {
        close(x.fd);
      } else {
        t = x, busy++;
      }
    }
    if (!busy) {
      if (next < n) plat::sleepMs(5);
      continue;
    }
    fd_set w;
    FD_ZERO(&w);
    int most = 0;
    for (auto& t : tries)
      if (t.fd >= 0) {
        FD_SET(t.fd, &w);
        most = std::max(most, t.fd);
      }
    timeval wait = {0, 20000};
    if (select(most + 1, nullptr, &w, nullptr, &wait) < 0) FD_ZERO(&w);
    std::vector<Try> answered;
    for (auto& t : tries) {
      if (t.fd < 0) continue;
      const bool ready = FD_ISSET(t.fd, &w);
      if (!ready && plat::ms() - t.at < (uint32_t)waitMs) continue;
      int e = 1;
      socklen_t size = sizeof e;
      if (ready && getsockopt(t.fd, SOL_SOCKET, SO_ERROR, &e, &size)) e = 1;
      close(t.fd);
      if (ready && !e) answered.push_back(t);
      t.fd = -1, busy--;
    }
    for (auto& t : answered) open(t);
    progress_ = (float)(next - busy) / n;
  }
  for (auto& t : tries)
    if (t.fd >= 0) close(t.fd);
}

WebPage NetScan::fetch(uint32_t ip, int port) {
  WebPage w;
  w.port = port, w.secure = secureWeb(port);
  if (w.secure) return w;
  const int fd = openSocket(SOCK_STREAM);
  if (fd < 0) return w;
  const uint32_t from = plat::ms();
  auto left = [&] { return kPageMs - (int)(plat::ms() - from); };
  auto ready = [&](bool write) {
    while (left() > 0 && on()) {
      fd_set s;
      FD_ZERO(&s);
      FD_SET(fd, &s);
      timeval t = {0, 50000};
      if (select(fd + 1, write ? nullptr : &s, write ? &s : nullptr, nullptr, &t) > 0) return true;
    }
    return false;
  };
  const sockaddr_in a = to(ip, port);
  std::string got;
  if ((!connect(fd, (const sockaddr*)&a, sizeof a) || errno == EINPROGRESS) && ready(true)) {
    const std::string ask = "GET / HTTP/1.0\r\nHost: " + ipText(ip) + "\r\nAccept: text/html\r\nConnection: close\r\n\r\n";
    if (send(fd, ask.data(), ask.size(), MSG_NOSIGNAL) == (int)ask.size())
      while (got.size() < kPageMost && ready(false)) {
        char b[512];
        const int n = recv(fd, b, sizeof b, 0);
        if (n <= 0) break;
        got.append(b, n);
        if (findText(got, "</title", got.size() > 600 ? got.size() - 600 : 0, got.size()) != std::string::npos) break;
      }
  }
  close(fd);
  if (!readPage(got, w)) w.port = 0;  // something else answers there
  return w;
}

static void keep(NetHost& h, const WebPage& w) {
  if (!w.port) return;
  for (auto& x : h.web)
    if (x.port == w.port) return void(x = w);
  h.web.insert(std::upper_bound(h.web.begin(), h.web.end(), w, [](const WebPage& a, const WebPage& b) { return a.port < b.port; }), w);
}
static void keep(NetHost& h, uint16_t port) {
  const auto at = std::lower_bound(h.open.begin(), h.open.end(), port);
  if (at == h.open.end() || *at != port) h.open.insert(at, port);
}

void NetScan::findPages() {
  progress_ = 0;
  std::vector<NetHost> all = hosts();
  std::erase_if(all, [](const NetHost& h) { return h.self; });
  const size_t each = std::size(kWebPorts);
  size_t shown = 0;
  tryAll(all.size() * each,
         [&](size_t i) {
           if (i / each > shown) change(all[shown].ip, [](NetHost& h) { h.looked = true; }), shown++;
           return Try{-1, all[i / each].ip, kWebPorts[i % each], 0};
         },
         kWebWaitMs,
         [&](const Try& t) {
           const WebPage w = fetch(t.ip, t.port);
           change(t.ip, [&](NetHost& h) { keep(h, (uint16_t)t.port), keep(h, w); });
         });
  if (on())
    for (auto& h : all) change(h.ip, [](NetHost& x) { x.looked = true; });
}

void NetScan::portsOn(uint32_t ip, bool all) {
  std::vector<uint16_t> list;  // the well-known ones first, so the news comes early
  for (auto& k : kKnown) list.push_back(k.port);
  const size_t known = list.size();
  for (int p = 1; p <= (all ? 65535 : 1024); p++)
    if (!std::count(list.begin(), list.begin() + known, p)) list.push_back(p);
  tryAll(list.size(), [&](size_t i) { return Try{-1, ip, list[i], 0}; }, kPortWaitMs,
         [&](const Try& t) {
           change(ip, [&](NetHost& h) { keep(h, (uint16_t)t.port); });
           if (!webPort(t.port)) return;
           const WebPage w = fetch(ip, t.port);
           change(ip, [&](NetHost& h) { keep(h, w); });
         });
  if (on()) change(ip, [&](NetHost& h) { h.scanned = all ? NetHost::Ports::All : std::max(h.scanned, NetHost::Ports::Usual); });
}
