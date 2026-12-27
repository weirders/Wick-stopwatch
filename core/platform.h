// What the shared code needs from the machine it runs on. Two versions exist:
// main/platform_esp.cpp (the StopWatch) and sim/platform_pc.cpp (a Linux PC).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace plat {
uint32_t ms();
void sleepMs(int ms);
void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void spawn(const char* name, int stackBytes, std::function<void()> fn);
// IPv4 address in network byte order, 0 if unknown. Tailnet names work too.
uint32_t resolve(const std::string& host);
// Makes sure a tailnet address can be reached (opens the WireGuard session). True for other addresses.
bool prepareRoute(uint32_t ipNetOrder, int port);
// True when Tailscale says that this device of the tailnet is not connected to it now.
bool tailscaleOff(uint32_t ipNetOrder);
// TLS to a server whose certificate must be valid for host. Never blocks after the connection is made.
struct Tls;
Tls* tlsOpen(uint32_t ipNetOrder, int port, const std::string& host, int timeoutMs, int& fd, std::string& why);  // why: the reason of a failure, for the user
int tlsRead(Tls* t, char* buf, size_t n);         // number of bytes, 0: nothing at the moment, -1: closed
int tlsWrite(Tls* t, const char* d, size_t n);    // the same
bool tlsPending(Tls* t);                          // bytes that are read already, which select() does not see
void tlsClose(Tls* t);
// SHA-256. shaEnd() also throws it away. False when something went wrong on the way.
struct Sha;
Sha* shaBegin();
void shaAdd(Sha* s, const void* data, size_t n);
bool shaEnd(Sha* s, uint8_t out[32]);
void randomBytes(uint8_t* out, size_t n);  // good enough for secrets
// For the link with the web app. A key pair on the curve P-256, thrown away by ecdhEnd(). pub: 4, x, y.
struct Ecdh;
Ecdh* ecdhBegin(uint8_t pub[65]);  // null: it failed
bool ecdhEnd(Ecdh* e, const uint8_t peer[65], uint8_t secret[32]);
// AES-256-GCM. out has room for 16 bytes more when sealing. False: it failed, or somebody changed it.
bool seal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* in, size_t n, uint8_t* out);
bool unseal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* in, size_t n, uint8_t* out);
// Makes it smaller, in the zlib format. 0: it does not fit. Only from one task.
size_t deflate(const uint8_t* in, size_t n, uint8_t* out, size_t room);
void* bigMemory(size_t n);  // where there is much of it. Null: none
bool httpGet(const std::string& url, std::vector<uint8_t>& out);
}  // namespace plat
