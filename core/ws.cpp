#include "ws.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <random>

static constexpr size_t kMaxMessage = 512 * 1024;

void WebSocket::close() {
  link_.close();
  rx_.clear();
  message_.clear();
  skip_ = 0;
  tooBig_ = false;
}

std::string WebSocket::why() const {
  if (!link_.why().empty()) return link_.why();
  return status_ == 101 ? "" : status_ ? "answered with HTTP " + std::to_string(status_) : "connected, but no answer";
}

bool WebSocket::connect(const Endpoint& e, const std::string& path, int timeoutMs) {
  close();
  status_ = 0;
  if (!link_.open(e, timeoutMs)) return false;
  // The key only has to be a base64 text of 16 bytes; the server's answer is not a security check.
  std::string req = "GET " + path + " HTTP/1.1\r\nHost: " + e.hostHeader() +
                    "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
                    "Sec-WebSocket-Key: c3RvcHdhdGNoLXJlbW90ZQ==\r\n\r\n";
  if (!link_.write(req.data(), req.size())) return false;
  uint32_t start = plat::ms();
  while (plat::ms() - start < (uint32_t)timeoutMs) {
    if (!link_.wait(200)) continue;
    char buf[512];
    int n = link_.read(buf, sizeof buf);
    if (n < 0) break;
    rx_.append(buf, n);
    size_t end = rx_.find("\r\n\r\n");
    if (end != std::string::npos) {
      if (rx_.compare(0, 9, "HTTP/1.1 ") == 0) status_ = atoi(rx_.c_str() + 9);
      if (status_ != 101) break;
      rx_.erase(0, end + 4);
      return true;
    }
    if (rx_.size() > 8192) break;
  }
  close();
  return false;
}

bool WebSocket::send(int opcode, const uint8_t* d, size_t n) {
  if (!isOpen()) return false;
  static std::random_device rnd;
  uint32_t r = rnd();
  uint8_t mask[4];
  memcpy(mask, &r, 4);
  std::string f;
  f.reserve(n + 14);
  f += (char)(0x80 | opcode);
  if (n < 126) {
    f += (char)(0x80 | n);
  } else if (n < 65536) {
    f += (char)(0x80 | 126);
    f += (char)(n >> 8);
    f += (char)n;
  } else {
    f += (char)(0x80 | 127);
    for (int i = 7; i >= 0; i--) f += (char)((uint64_t)n >> (8 * i));
  }
  f.append((char*)mask, 4);
  for (size_t i = 0; i < n; i++) f += (char)(d[i] ^ mask[i & 3]);
  return link_.write(f.data(), f.size());
}

// Takes one frame from rx_. Returns false if more bytes are needed (or the socket was closed).
bool WebSocket::parse(std::string& out, Result& got) {
  auto finish = [&] {
    got = tooBig_ ? TooBig : Text;
    if (!tooBig_) out.swap(message_);
    message_.clear();
    tooBig_ = false;
  };
  if (skip_) {
    size_t n = std::min<uint64_t>(skip_, rx_.size());
    rx_.erase(0, n);
    skip_ -= n;
    if (skip_) return false;
    if (lastFrame_) finish();
    return true;
  }
  if (rx_.size() < 2) return false;
  const uint8_t* p = (const uint8_t*)rx_.data();
  bool fin = p[0] & 0x80, masked = p[1] & 0x80;
  int op = p[0] & 15;
  uint64_t len = p[1] & 127;
  size_t head = 2;
  if (len == 126) {
    if (rx_.size() < 4) return false;
    len = p[2] << 8 | p[3];
    head = 4;
  } else if (len == 127) {
    if (rx_.size() < 10) return false;
    len = 0;
    for (int i = 0; i < 8; i++) len = len << 8 | p[2 + i];
    head = 10;
  }
  if (masked || (op > 2 && len > 125)) {  // not allowed
    close();
    return false;
  }
  if (op <= 2 && (tooBig_ || message_.size() + len > kMaxMessage)) {
    plat::log("ws: skipping a message of %u bytes", (unsigned)(message_.size() + len));
    tooBig_ = true;
    std::string().swap(message_);
    rx_.erase(0, head);
    skip_ = len;
    lastFrame_ = fin;
    if (!len && fin) finish();
    return true;
  }
  if (rx_.size() < head + len) return false;
  if (op <= 2) {
    message_.append(rx_, head, len);
    rx_.erase(0, head + len);
    if (fin) finish();
    return true;
  }
  std::string body = rx_.substr(head, len);
  rx_.erase(0, head + len);
  if (op == 9) {
    send(10, (const uint8_t*)body.data(), body.size());
  } else if (op == 8) {
    close();
    return false;
  }
  return true;
}

WebSocket::Result WebSocket::poll(std::string& out, int timeoutMs) {
  uint32_t start = plat::ms();
  for (;;) {
    Result got = Nothing;
    while (isOpen() && parse(out, got))
      if (got != Nothing) return got;
    if (!isOpen()) return Closed;
    int left = std::max(0, timeoutMs - (int)(plat::ms() - start));
    if (!link_.wait(left)) return Nothing;
    char buf[2048];
    int n = link_.read(buf, sizeof buf);
    if (n < 0) {
      close();
      return Closed;
    }
    rx_.append(buf, n);
  }
}
