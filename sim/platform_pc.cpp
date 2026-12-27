#include <arpa/inet.h>
#include <curl/curl.h>
#include <fcntl.h>
#include <netdb.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/time.h>
#include <unistd.h>
#include <zlib.h>

#include <chrono>
#include <thread>

#include "../core/platform.h"

namespace plat {
uint32_t ms() {
  static auto t0 = std::chrono::steady_clock::now();
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
}
void sleepMs(int n) { std::this_thread::sleep_for(std::chrono::milliseconds(n)); }
void log(const char* f, ...) {
  va_list a;
  va_start(a, f);
  vfprintf(stderr, f, a);
  va_end(a);
  fputc('\n', stderr);
}
void spawn(const char*, int, std::function<void()> fn) { std::thread(fn).detach(); }
uint32_t resolve(const std::string& h) {
  addrinfo hint{}, *r = nullptr;
  hint.ai_family = AF_INET;
  if (getaddrinfo(h.c_str(), nullptr, &hint, &r) || !r) return 0;
  uint32_t ip = ((sockaddr_in*)r->ai_addr)->sin_addr.s_addr;
  freeaddrinfo(r);
  return ip;
}
bool prepareRoute(uint32_t, int) { return true; }
bool tailscaleOff(uint32_t ip) { return ip == inet_addr("100.64.0.9"); }  // for trying the screens

struct Sha {
  EVP_MD_CTX* c;
};
Sha* shaBegin() {
  auto* s = new Sha{EVP_MD_CTX_new()};
  EVP_DigestInit_ex(s->c, EVP_sha256(), nullptr);
  return s;
}
void shaAdd(Sha* s, const void* d, size_t n) { EVP_DigestUpdate(s->c, d, n); }
bool shaEnd(Sha* s, uint8_t out[32]) {
  const bool ok = EVP_DigestFinal_ex(s->c, out, nullptr) == 1;
  EVP_MD_CTX_free(s->c);
  delete s;
  return ok;
}
void randomBytes(uint8_t* out, size_t n) { RAND_bytes(out, n); }

struct Ecdh {
  EVP_PKEY* key;
};
Ecdh* ecdhBegin(uint8_t pub[65]) {
  EVP_PKEY* k = EVP_EC_gen("P-256");
  size_t n = 0;
  if (!k || !EVP_PKEY_get_octet_string_param(k, "encoded-pub-key", pub, 65, &n) || n != 65) return nullptr;
  return new Ecdh{k};
}
bool ecdhEnd(Ecdh* e, const uint8_t peer[65], uint8_t secret[32]) {
  if (!e) return false;
  bool ok = false;
  if (peer) {
    EVP_PKEY* other = EVP_PKEY_new();
    size_t n = 32;
    EVP_PKEY_CTX* c = nullptr;
    ok = EVP_PKEY_copy_parameters(other, e->key) && EVP_PKEY_set1_encoded_public_key(other, peer, 65) && (c = EVP_PKEY_CTX_new(e->key, nullptr)) &&
         EVP_PKEY_derive_init(c) == 1 && EVP_PKEY_derive_set_peer(c, other) == 1 && EVP_PKEY_derive(c, secret, &n) == 1 && n == 32;
    EVP_PKEY_CTX_free(c);
    EVP_PKEY_free(other);
  }
  EVP_PKEY_free(e->key);
  delete e;
  return ok;
}
bool seal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* in, size_t n, uint8_t* out) {
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  int m = 0;
  const bool ok = EVP_EncryptInit_ex(c, EVP_aes_256_gcm(), nullptr, key, nonce) && EVP_EncryptUpdate(c, out, &m, in, n) && EVP_EncryptFinal_ex(c, out + n, &m) &&
                  EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, out + n);
  EVP_CIPHER_CTX_free(c);
  return ok;
}
bool unseal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* in, size_t n, uint8_t* out) {
  if (n < 16) return false;
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  int m = 0;
  const bool ok = EVP_DecryptInit_ex(c, EVP_aes_256_gcm(), nullptr, key, nonce) && EVP_DecryptUpdate(c, out, &m, in, n - 16) &&
                  EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, 16, (void*)(in + n - 16)) && EVP_DecryptFinal_ex(c, out + n - 16, &m) > 0;
  EVP_CIPHER_CTX_free(c);
  return ok;
}
size_t deflate(const uint8_t* in, size_t n, uint8_t* out, size_t room) {
  uLongf made = room;
  return compress2(out, &made, in, n, 3) == Z_OK ? made : 0;
}
void* bigMemory(size_t n) { return malloc(n); }

struct Tls {
  SSL* ssl;
  int fd;
};

Tls* tlsOpen(uint32_t ip, int port, const std::string& host, int timeoutMs, int& fd, std::string& why) {
  static SSL_CTX* ctx = [] {
    SSL_CTX* c = SSL_CTX_new(TLS_client_method());
    SSL_CTX_set_default_verify_paths(c);  // SSL_CERT_FILE names another list, for tests
    SSL_CTX_set_verify(c, SSL_VERIFY_PEER, nullptr);
    return c;
  }();
  int s = socket(AF_INET, SOCK_STREAM, 0);
  timeval tv{timeoutMs / 1000, 0};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  a.sin_addr.s_addr = ip;
  SSL* ssl = SSL_new(ctx);
  SSL_set_fd(ssl, s);
  SSL_set_tlsext_host_name(ssl, host.c_str());
  SSL_set1_host(ssl, host.c_str());
  if (connect(s, (sockaddr*)&a, sizeof a) != 0 || SSL_connect(ssl) != 1) {
    why = SSL_get_verify_result(ssl) != X509_V_OK ? "certificate refused" : "HTTPS failed on port " + std::to_string(port);
    SSL_free(ssl);
    ::close(s);
    return nullptr;
  }
  fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
  fd = s;
  return new Tls{ssl, s};
}

static int tlsResult(Tls* t, int r) {
  if (r > 0) return r;
  int e = SSL_get_error(t->ssl, r);
  return e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE ? 0 : -1;
}
int tlsRead(Tls* t, char* buf, size_t n) { return tlsResult(t, SSL_read(t->ssl, buf, n)); }
int tlsWrite(Tls* t, const char* d, size_t n) { return tlsResult(t, SSL_write(t->ssl, d, n)); }
bool tlsPending(Tls* t) { return SSL_pending(t->ssl) > 0; }
void tlsClose(Tls* t) {
  SSL_free(t->ssl);
  ::close(t->fd);
  delete t;
}

static size_t onData(char* p, size_t s, size_t n, void* u) {
  ((std::string*)u)->append(p, s * n);
  return s * n;
}
static bool request(const std::string& url, std::string& out, long& code) {
  CURL* c = curl_easy_init();
  curl_easy_setopt(c, CURLOPT_URL, url.c_str());
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
  curl_easy_setopt(c, CURLOPT_USERAGENT, "stopwatch-remote-sim/0.1");
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onData);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &out);
  bool ok = curl_easy_perform(c) == CURLE_OK;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
  curl_easy_cleanup(c);
  return ok;
}
bool httpGet(const std::string& url, std::vector<uint8_t>& out) {
  std::string s;
  long code = 0;
  if (!request(url, s, code) || code != 200) return false;
  out.assign(s.begin(), s.end());
  return true;
}
}  // namespace plat
