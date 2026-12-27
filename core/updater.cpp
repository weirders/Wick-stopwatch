#include "updater.h"

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <memory>

#include "hmac.h"
#include "platform.h"

static constexpr int kLineMs = 5000;    // for somebody who connects and says nothing
static constexpr int kStallMs = 20000;  // no more of the file comes
static constexpr size_t kPiece = 16384;
static constexpr size_t kLine = 200;

static std::string hex(const uint8_t* d, size_t n) {
  static const char* digits = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) s += digits[d[i] >> 4], s += digits[d[i] & 15];
  return s;
}

static std::string sha(plat::Sha* s) {
  uint8_t out[32];
  return plat::shaEnd(s, out) ? hex(out, sizeof out) : "";
}

static std::string mac(const Updater::Key& key, const std::string& text) {
  uint8_t out[32];
  static_assert(sizeof key == 32);
  return hmac(key.data(), {text}, out) ? hex(out, sizeof out) : "";
}

static bool same(const std::string& a, const std::string& b) {  // takes the same time wherever they differ
  if (a.size() != b.size() || a.empty()) return false;
  uint8_t d = 0;
  for (size_t i = 0; i < a.size(); i++) d |= a[i] ^ b[i];
  return !d;
}

static bool ready(int fd, bool write, int ms) {
  fd_set set;
  FD_ZERO(&set);
  FD_SET(fd, &set);
  timeval tv{ms / 1000, (ms % 1000) * 1000};
  return select(fd + 1, write ? nullptr : &set, write ? &set : nullptr, nullptr, &tv) > 0;
}

static bool say(int fd, const std::string& s) {
  const std::string l = s + "\n";
  for (size_t at = 0; at < l.size();) {
    if (!ready(fd, true, kLineMs)) return false;
    const int n = send(fd, l.data() + at, l.size() - at, MSG_NOSIGNAL);
    if (n <= 0) return false;
    at += n;
  }
  return true;
}

// Byte by byte, so nothing of the file that may follow is lost.
static std::string readLine(int fd) {
  std::string l;
  const uint32_t from = plat::ms();
  for (char c;;) {
    const int left = kLineMs - (int)(plat::ms() - from);
    if (left <= 0 || l.size() > kLine || !ready(fd, false, left) || recv(fd, &c, 1, 0) != 1) return "";
    if (c == '\n') return l;
    l += c;
  }
}

static void unblock(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }

static int openPort(int type) {
  const int fd = socket(AF_INET, type, 0);
  if (fd < 0) return -1;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(Updater::kPort);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, (sockaddr*)&a, sizeof a) != 0 || (type == SOCK_STREAM && listen(fd, 1) != 0)) {
    ::close(fd);
    return -1;
  }
  unblock(fd);
  return fd;
}

void Updater::setKey(const Key& k) {
  std::lock_guard<std::mutex> l(mutex_);
  key_ = k;
  hasKey_ = true;
}

bool Updater::key(Key& k) const {
  std::lock_guard<std::mutex> l(mutex_);
  k = key_;
  return hasKey_;
}

std::string Updater::why() const {
  std::lock_guard<std::mutex> l(mutex_);
  return why_;
}

void Updater::set(Phase p, const std::string& why) {
  {
    std::lock_guard<std::mutex> l(mutex_);
    why_ = why;
  }
  phase_ = p;
}

void Updater::close() {
  if (phase_ == Phase::Failed || phase_ == Phase::Restarting) phase_ = Phase::None;
}

void Updater::run(const std::function<bool()>& up, Store& store, const Machine& machine) {
  int tcp = -1, udp = -1;
  for (;;) {
    Key k;
    if (!up() || !key(k)) {
      if (tcp >= 0) ::close(tcp);
      if (udp >= 0) ::close(udp);
      tcp = udp = -1;
      plat::sleepMs(500);
      continue;
    }
    if (tcp < 0) tcp = openPort(SOCK_STREAM);
    if (udp < 0) udp = openPort(SOCK_DGRAM);
    if (tcp < 0) {
      plat::sleepMs(5000);
      continue;
    }
    fd_set set;
    FD_ZERO(&set);
    FD_SET(tcp, &set);
    if (udp >= 0) FD_SET(udp, &set);
    timeval tv{1, 0};
    if (select(std::max(tcp, udp) + 1, &set, nullptr, nullptr, &tv) <= 0) continue;
    if (udp >= 0 && FD_ISSET(udp, &set)) {
      char b[32];
      sockaddr_in from{};
      socklen_t len = sizeof from;
      const int n = recvfrom(udp, b, sizeof b, 0, (sockaddr*)&from, &len);
      if (n == 10 && !memcmp(b, "STOPWATCH?", 10)) sendto(udp, "STOPWATCH!", 10, 0, (sockaddr*)&from, len);
    }
    if (FD_ISSET(tcp, &set)) {
      const int fd = accept(tcp, nullptr, nullptr);
      if (fd < 0) continue;
      unblock(fd);
      int one = 1;
      setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
      serve(fd, store, machine);
      shutdown(fd, SHUT_WR);  // and take what still comes, or the PC does not get to read the last line
      char rest[256];
      for (const uint32_t from = plat::ms(); plat::ms() - from < 2000 && ready(fd, false, 500) && recv(fd, rest, sizeof rest, 0) > 0;) {}
      ::close(fd);
    }
  }
}

void Updater::serve(int fd, Store& store, const Machine& machine) {
  uint8_t random[16];
  plat::randomBytes(random, sizeof random);
  const std::string nonce = hex(random, sizeof random), address = machine.tailnetAddress();
  if (!say(fd, "STOPWATCH 1 " + nonce + " " + machine.build + " " + (address.empty() ? "-" : address))) return;
  std::string words[4];  // no stream for this: that takes 190 KB of the flash
  int n = 0;
  for (char c : readLine(fd))
    if (c != ' ') words[n] += c;
    else if (++n == 4) return;
  const std::string &what = words[0], &size = words[1], &hash = words[2], &sign = words[what == "UPDATE" ? 3 : 1];
  Key k;
  if (!key(k)) return;
  const std::string signedText = what == "UPDATE" ? "UPDATE " + nonce + " " + size + " " + hash : "HELLO " + nonce;
  if (!same(sign, mac(k, signedText))) {
    plat::log("update: refused, wrong key");
    say(fd, "NO wrong key");
    return;
  }
  machine.known();
  if (what != "UPDATE") {
    say(fd, "OK");
    return;
  }
  const size_t bytes = strtoul(size.c_str(), nullptr, 10);
  std::string why = machine.busy();
  if (why.empty() && (phase_ == Phase::Restarting || bytes < kMinSize || hash.size() != 64)) why = "that is no firmware";
  if (!why.empty()) {
    say(fd, "NO " + why);
    return;
  }
  receive(fd, bytes, hash, store);
}

bool Updater::receive(int fd, size_t size, const std::string& hash, Store& store) {
  percent_ = 0;
  set(Phase::Receiving);
  std::string why;
  plat::log("update: %u bytes come", (unsigned)size);
  auto buf = std::unique_ptr<uint8_t[]>(new (std::nothrow) uint8_t[kPiece]);
  bool open = buf && store.begin(size, why), good = open && say(fd, "OK");
  if (!buf) why = "not enough memory";
  plat::Sha* sum = plat::shaBegin();
  size_t got = 0, have = 0;
  int told = 0;
  while (good && got < size) {
    if (!ready(fd, false, kStallMs)) {
      good = false;
      break;
    }
    const int n = recv(fd, buf.get() + have, std::min(kPiece - have, size - got), 0);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue;
    if (n <= 0) {
      good = false;
      break;
    }
    have += n, got += n;
    if (have < kPiece && got < size) continue;
    plat::shaAdd(sum, buf.get(), have);
    good = store.write(buf.get(), have, why);
    have = 0;
    percent_ = (int)(got * 100ULL / size);
    if (good && percent_ >= told + 2) good = say(fd, "AT " + std::to_string(told = percent_));
  }
  const std::string is = sha(sum);
  if (good) {
    set(Phase::Checking);
    if (!same(is, hash)) good = false, why = "the file arrived damaged";
  }
  if (good) {
    open = false;  // finish() cleans up by itself
    good = store.finish(why);
  }
  if (open) store.abort();
  if (!good) {
    if (why.empty()) why = "the connection was lost";
    plat::log("update: failed at %u bytes, %s", (unsigned)got, why.c_str());
    say(fd, "NO " + why);
    set(Phase::Failed, why);
    return false;
  }
  plat::log("update: complete");
  say(fd, "DONE");
  set(Phase::Restarting);
  return true;
}
