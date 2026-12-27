// One connection to a server: a plain socket, or TLS when the address starts with https.
// Over the tailnet WireGuard already encrypts, so plain is fine there.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "platform.h"

// Where a service lives.
struct Endpoint {
  std::string host;
  int port = 0;
  bool tls = false;

  // Takes "https://name", "http://name:8080" and so on. False when it is something else.
  bool parse(const std::string& url);
  std::string hostHeader() const { return port == (tls ? 443 : 80) ? host : host + ":" + std::to_string(port); }
};

class Link {
 public:
  Link() = default;
  Link(const Link&) = delete;
  Link& operator=(const Link&) = delete;
  ~Link() { close(); }
  // Finds the host and opens the way through the tailnet first.
  bool open(const Endpoint& e, int timeoutMs);
  int read(char* buf, size_t n);  // number of bytes, 0: nothing at the moment, -1: closed
  bool write(const char* d, size_t n);  // all of it
  bool wait(int timeoutMs);  // true when there is something to read
  void close();
  const std::string& why() const { return why_; }  // the reason that open() failed, for the user
  bool isOpen() const { return fd_ >= 0; }

 private:
  int fd_ = -1;
  std::string why_;
  plat::Tls* tls_ = nullptr;
};
