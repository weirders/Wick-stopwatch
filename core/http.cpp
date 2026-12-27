#include "http.h"

#include <ctype.h>
#include <stdlib.h>

static constexpr size_t kMaxAnswer = 512 * 1024;

// The value of a header, name in lower case with the colon.
static std::string header(const std::string& head, const std::string& name) {
  for (size_t at = head.find("\r\n"); at != std::string::npos; at = head.find("\r\n", at + 2)) {
    size_t i = 0;
    while (i < name.size() && at + 2 + i < head.size() && tolower((unsigned char)head[at + 2 + i]) == name[i]) i++;
    if (i < name.size()) continue;
    size_t start = head.find_first_not_of(' ', at + 2 + i), end = head.find("\r\n", at + 2);
    return start >= end ? "" : head.substr(start, end - start);
  }
  return "";
}

// Takes the pieces of a chunked body out of raw. 1: complete, 0: more to come, -1: not valid.
static int unchunk(const std::string& raw, std::string& out) {
  out.clear();
  size_t at = 0;
  for (;;) {
    size_t eol = raw.find("\r\n", at);
    if (eol == std::string::npos) return 0;
    char* end;
    unsigned long n = strtoul(raw.c_str() + at, &end, 16);
    if (end == raw.c_str() + at || n > kMaxAnswer) return -1;
    if (!n) return 1;
    if (raw.size() < eol + 2 + n + 2) return 0;
    out.append(raw, eol + 2, n);
    at = eol + 2 + n + 2;
  }
}

int httpRequest(const Endpoint& e, const std::string& method, const std::string& path, const std::string& headers, size_t bodySize,
                const std::function<bool(Link&)>& body, std::string& answer, int timeoutMs) {
  answer.clear();
  Link link;
  if (!link.open(e, 10000)) return 0;
  std::string head = method + " " + path + " HTTP/1.1\r\nHost: " + e.hostHeader() + "\r\nConnection: close\r\n" + headers;
  if (body) head += "Content-Length: " + std::to_string(bodySize) + "\r\n";
  head += "\r\n";
  if (!link.write(head.data(), head.size()) || (body && !body(link))) return 0;

  std::string raw;
  size_t bodyAt = 0;
  int status = 0;
  long length = -1;
  bool chunked = false, closed = false;
  uint32_t start = plat::ms();
  while (plat::ms() - start < (uint32_t)timeoutMs && raw.size() < kMaxAnswer) {
    if (link.wait(200)) {
      char buf[2048];
      int n = link.read(buf, sizeof buf);
      if (n > 0) raw.append(buf, n);
      closed = n < 0;
      if (n == 0) continue;
    } else {
      continue;
    }
    if (!bodyAt) {
      size_t end = raw.find("\r\n\r\n");
      if (end != std::string::npos) {
        head = raw.substr(0, end + 2);
        bodyAt = end + 4;
        if (head.compare(0, 7, "HTTP/1.") == 0) status = atoi(head.c_str() + 9);
        chunked = header(head, "transfer-encoding:").find("chunked") != std::string::npos;
        std::string l = header(head, "content-length:");
        if (!l.empty()) length = atol(l.c_str());
        raw.erase(0, bodyAt);
      }
    }
    if (bodyAt) {
      if (chunked) {
        int done = unchunk(raw, answer);
        if (done) return done > 0 ? status : 0;
      } else if (length >= 0 ? raw.size() >= (size_t)length : closed) {
        answer.swap(raw);
        return status;
      }
    }
    if (closed) break;
  }
  return 0;
}
