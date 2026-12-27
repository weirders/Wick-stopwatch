#include "link.h"

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

static constexpr uint32_t kStallMs = 8000;  // give up writing when the other side takes nothing for this long

static bool waitFd(int fd, bool write, int timeoutMs) {
  fd_set set;
  FD_ZERO(&set);
  FD_SET(fd, &set);
  timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
  return select(fd + 1, write ? nullptr : &set, write ? &set : nullptr, nullptr, &tv) > 0;
}

static int connectTo(uint32_t ip, int port, int timeoutMs) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return -1;
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  a.sin_addr.s_addr = ip;
  int err = 0;
  socklen_t len = sizeof err;
  if (::connect(fd, (sockaddr*)&a, sizeof a) != 0 &&
      (errno != EINPROGRESS || !waitFd(fd, true, timeoutMs) ||
       getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0 || err != 0)) {
    ::close(fd);
    return -1;
  }
  return fd;
}

bool Endpoint::parse(const std::string& url) {
  size_t start = url.rfind("https://", 0) == 0 ? 8 : url.rfind("http://", 0) == 0 ? 7 : 0;
  if (!start) return false;
  tls = start == 8;
  size_t end = url.find('/', start);
  if (end != std::string::npos && end + 1 != url.size()) return false;  // no path
  std::string rest = url.substr(start, end == std::string::npos ? end : end - start);
  size_t colon = rest.find(':');
  host = rest.substr(0, colon);
  port = colon == std::string::npos ? (tls ? 443 : 80) : atoi(rest.c_str() + colon + 1);
  return !host.empty() && port > 0 && port < 65536;
}

bool Link::open(const Endpoint& e, int timeoutMs) {
  close();
  uint32_t ip = plat::resolve(e.host);
  why_.clear();
  if (!ip) return why_ = "name not found: " + e.host, false;
  why_ = "no answer on port " + std::to_string(e.port);
  if (!plat::prepareRoute(ip, e.port)) {
    if (plat::tailscaleOff(ip)) why_ = "Tailscale is off on that device";
    return false;
  }
  if (e.tls) tls_ = plat::tlsOpen(ip, e.port, e.host, timeoutMs, fd_, why_);
  else fd_ = connectTo(ip, e.port, timeoutMs);
  if (fd_ < 0) {
    if (plat::tailscaleOff(ip)) why_ = "Tailscale is off on that device";
    return false;
  }
  why_.clear();
  int one = 1;
  setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  return true;
}

void Link::close() {
  if (tls_) plat::tlsClose(tls_);  // also closes the socket
  else if (fd_ >= 0) ::close(fd_);
  tls_ = nullptr;
  fd_ = -1;
}

int Link::read(char* buf, size_t n) {
  if (fd_ < 0) return -1;
  int r;
  if (tls_) {
    r = plat::tlsRead(tls_, buf, n);
  } else {
    r = recv(fd_, buf, n, 0);
    if (r == 0) r = -1;
    else if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) r = 0;
  }
  if (r < 0) close();
  return r;
}

bool Link::write(const char* d, size_t n) {
  uint32_t last = plat::ms();
  while (n && fd_ >= 0) {
    int w;
    if (tls_) {
      w = plat::tlsWrite(tls_, d, n);
    } else {
      w = ::send(fd_, d, n, 0);
      if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) w = 0;
    }
    if (w > 0) {
      d += w;
      n -= w;
      last = plat::ms();
    } else if (w == 0 && plat::ms() - last < kStallMs) {
      waitFd(fd_, true, 200);
    } else {
      close();
    }
  }
  return fd_ >= 0;
}

bool Link::wait(int timeoutMs) { return fd_ >= 0 && ((tls_ && plat::tlsPending(tls_)) || waitFd(fd_, false, timeoutMs)); }
