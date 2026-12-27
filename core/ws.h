// Small WebSocket client.
#pragma once
#include <cstdint>
#include <string>

#include "link.h"

class WebSocket {
 public:
  enum Result { Nothing, Text, TooBig, Closed };  // TooBig: a message was thrown away, the connection is fine
  // On failure, status() has the HTTP code of a server that refused, or 0 when there was no answer.
  bool connect(const Endpoint& e, const std::string& path, int timeoutMs);
  int status() const { return status_; }
  std::string why() const;  // the reason that connect() failed, for the user
  bool sendText(const std::string& s) { return send(1, (const uint8_t*)s.data(), s.size()); }
  bool sendBinary(const uint8_t* d, size_t n) { return send(2, d, n); }
  // Waits up to timeoutMs for a complete text message.
  Result poll(std::string& out, int timeoutMs);
  void close();
  bool isOpen() const { return link_.isOpen(); }

 private:
  bool send(int opcode, const uint8_t* d, size_t n);
  bool parse(std::string& out, Result& got);
  Link link_;
  std::string rx_, message_;
  uint64_t skip_ = 0;     // bytes still to come of a frame that is too big
  bool tooBig_ = false;   // this holds for the message that is coming in
  bool lastFrame_ = false;
  int status_ = 0;
};
