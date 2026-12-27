#include "platform_esp.h"

#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <esp_tls.h>
#include <fcntl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/task.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <miniz.h>
#include <psa/crypto.h>
#include <stdarg.h>
#include <string.h>

#include "platform.h"

static const char* TAG = "remote";
static const char* kUserAgent = "M5StopWatch-remote/0.1 (personal device)";
static microlink_t* s_ml = nullptr;
void setTailnet(microlink_t* ml) { s_ml = ml; }

static bool isTailnetIp(uint32_t hostOrder) { return (hostOrder >> 22) == (0x64400000u >> 22); }  // 100.64.0.0/10

namespace plat {
uint32_t ms() { return (uint32_t)(esp_timer_get_time() / 1000); }
void sleepMs(int n) { vTaskDelay(pdMS_TO_TICKS(n)); }

void log(const char* f, ...) {
  char b[256];
  va_list a;
  va_start(a, f);
  vsnprintf(b, sizeof b, f, a);
  va_end(a);
  ESP_LOGI(TAG, "%s", b);
}

void spawn(const char* name, int stack, std::function<void()> fn) {
  auto* f = new std::function<void()>(std::move(fn));
  // The stacks go in PSRAM, because internal memory is scarce. Such a task must not write to flash.
  BaseType_t ok = xTaskCreateWithCaps(
      [](void* p) {
        auto* f = (std::function<void()>*)p;
        (*f)();
        delete f;
        vTaskDeleteWithCaps(nullptr);
      },
      name, stack, f, 4, nullptr, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (ok != pdPASS) {
    ESP_LOGE(TAG, "no memory for task %s", name);
    delete f;
  }
}

uint32_t resolve(const std::string& host) {
  in_addr a;
  if (inet_aton(host.c_str(), &a)) return a.s_addr;
  if (s_ml && microlink_is_connected(s_ml)) {
    uint32_t ip = microlink_resolve(s_ml, host.c_str());
    if (ip) return htonl(ip);
  }
  addrinfo hint{}, *r = nullptr;
  hint.ai_family = AF_INET;
  if (getaddrinfo(host.c_str(), nullptr, &hint, &r) != 0 || !r) return 0;
  uint32_t ip = ((sockaddr_in*)r->ai_addr)->sin_addr.s_addr;
  freeaddrinfo(r);
  return ip;
}

bool prepareRoute(uint32_t ipNet, int port) {
  uint32_t ip = ntohl(ipNet);
  if (!isTailnetIp(ip)) return true;
  if (!s_ml || !microlink_is_connected(s_ml)) return false;
  // MicroLink's own connect wakes the peer and waits for the WireGuard handshake.
  // After that, ordinary sockets are routed through the tunnel too.
  auto* s = microlink_tcp_connect(s_ml, ip, port, 15000);
  if (!s) return false;
  microlink_tcp_close(s);
  return true;
}

struct Sha {
  psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
  bool ok = false;
};
Sha* shaBegin() {
  auto* s = new Sha;
  s->ok = psa_crypto_init() == PSA_SUCCESS && psa_hash_setup(&s->op, PSA_ALG_SHA_256) == PSA_SUCCESS;
  return s;
}
void shaAdd(Sha* s, const void* d, size_t n) { s->ok = s->ok && psa_hash_update(&s->op, (const uint8_t*)d, n) == PSA_SUCCESS; }
bool shaEnd(Sha* s, uint8_t out[32]) {
  size_t n = 0;
  const bool ok = s->ok && psa_hash_finish(&s->op, out, 32, &n) == PSA_SUCCESS && n == 32;
  if (!ok) psa_hash_abort(&s->op);
  delete s;
  return ok;
}
void randomBytes(uint8_t* out, size_t n) { esp_fill_random(out, n); }  // truly random while Wi-Fi is on

struct Ecdh {
  psa_key_id_t key;
};
Ecdh* ecdhBegin(uint8_t pub[65]) {
  if (psa_crypto_init() != PSA_SUCCESS) return nullptr;
  psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_usage_flags(&a, PSA_KEY_USAGE_DERIVE);
  psa_set_key_algorithm(&a, PSA_ALG_ECDH);
  psa_set_key_type(&a, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
  psa_set_key_bits(&a, 256);
  psa_key_id_t key;
  if (psa_generate_key(&a, &key) != PSA_SUCCESS) return nullptr;
  size_t n = 0;
  if (psa_export_public_key(key, pub, 65, &n) != PSA_SUCCESS || n != 65) {
    psa_destroy_key(key);
    return nullptr;
  }
  return new Ecdh{key};
}
bool ecdhEnd(Ecdh* e, const uint8_t peer[65], uint8_t secret[32]) {
  if (!e) return false;
  size_t n = 0;
  const bool ok = peer && psa_raw_key_agreement(PSA_ALG_ECDH, e->key, peer, 65, secret, 32, &n) == PSA_SUCCESS && n == 32;
  psa_destroy_key(e->key);
  delete e;
  return ok;
}

static bool aes(const uint8_t key[32], psa_key_usage_t use, const std::function<bool(psa_key_id_t)>& with) {
  psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_usage_flags(&a, use);
  psa_set_key_algorithm(&a, PSA_ALG_GCM);
  psa_set_key_type(&a, PSA_KEY_TYPE_AES);
  psa_set_key_bits(&a, 256);
  psa_key_id_t id;
  if (psa_crypto_init() != PSA_SUCCESS || psa_import_key(&a, key, 32, &id) != PSA_SUCCESS) return false;
  const bool ok = with(id);
  psa_destroy_key(id);
  return ok;
}
bool seal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* in, size_t n, uint8_t* out) {
  size_t got = 0;
  return aes(key, PSA_KEY_USAGE_ENCRYPT, [&](psa_key_id_t id) { return psa_aead_encrypt(id, PSA_ALG_GCM, nonce, 12, nullptr, 0, in, n, out, n + 16, &got) == PSA_SUCCESS; }) && got == n + 16;
}
bool unseal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* in, size_t n, uint8_t* out) {
  size_t got = 0;
  return n >= 16 && aes(key, PSA_KEY_USAGE_DECRYPT, [&](psa_key_id_t id) { return psa_aead_decrypt(id, PSA_ALG_GCM, nonce, 12, nullptr, 0, in, n, out, n - 16, &got) == PSA_SUCCESS; }) && got == n - 16;
}

size_t deflate(const uint8_t* in, size_t n, uint8_t* out, size_t room) {
  static auto* c = (tdefl_compressor*)heap_caps_malloc(sizeof(tdefl_compressor), MALLOC_CAP_SPIRAM);
  if (!c || tdefl_init(c, nullptr, nullptr, 12 | TDEFL_GREEDY_PARSING_FLAG | TDEFL_WRITE_ZLIB_HEADER) != TDEFL_STATUS_OKAY) return 0;
  size_t took = n, made = room;
  return tdefl_compress(c, in, &took, out, &made, TDEFL_FINISH) == TDEFL_STATUS_DONE && took == n ? made : 0;
}
void* bigMemory(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }

// The connection is made to the address, because DNS does not know tailnet names. The certificate must match the name.
Tls* tlsOpen(uint32_t ip, int port, const std::string& host, int timeoutMs, int& fd, std::string& why) {
  esp_tls_cfg_t c = {};
  c.common_name = host.c_str();
  c.crt_bundle_attach = esp_crt_bundle_attach;
  c.timeout_ms = timeoutMs;
  esp_tls_t* t = esp_tls_init();
  if (!t) return nullptr;
  char b[16];
  inet_ntoa_r(ip, b, sizeof b);
  if (esp_tls_conn_new_sync(b, strlen(b), port, &c, t) != 1 || esp_tls_get_conn_sockfd(t, &fd) != ESP_OK) {
    esp_tls_error_handle_t err = nullptr;
    int code = 0, flags = 0;
    if (esp_tls_get_error_handle(t, &err) == ESP_OK) esp_tls_get_and_clear_last_error(err, &code, &flags);
    char w[48];
    code = abs(code);
    if (flags || code == 0x2700 || code == 0x3000) snprintf(w, sizeof w, "certificate refused (0x%x)", code);
    else snprintf(w, sizeof w, "HTTPS failed on port %d (0x%x)", port, code);
    why = w;
    esp_tls_conn_destroy(t);
    fd = -1;
    return nullptr;
  }
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  return (Tls*)t;
}

static bool later(int r) { return r == ESP_TLS_ERR_SSL_WANT_READ || r == ESP_TLS_ERR_SSL_WANT_WRITE; }

int tlsRead(Tls* t, char* buf, size_t n) {
  int r = esp_tls_conn_read((esp_tls_t*)t, buf, n);
  return r > 0 ? r : later(r) ? 0 : -1;
}

int tlsWrite(Tls* t, const char* d, size_t n) {
  int r = esp_tls_conn_write((esp_tls_t*)t, d, n);
  return r > 0 ? r : later(r) ? 0 : -1;
}

bool tlsPending(Tls* t) { return esp_tls_get_bytes_avail((esp_tls_t*)t) > 0; }
void tlsClose(Tls* t) { esp_tls_conn_destroy((esp_tls_t*)t); }

bool tailscaleOff(uint32_t ipNet) {
  if (!s_ml) return false;
  microlink_peer_info_t p;
  for (int i = 0; i < microlink_get_peer_count(s_ml); i++)
    if (microlink_get_peer_info(s_ml, i, &p) == ESP_OK && p.vpn_ip == ntohl(ipNet)) return !p.online;
  return false;
}

// Tailnet names are unknown to DNS, so put the address in the URL. Only for http: TLS needs the name.
static std::string routeUrl(const std::string& url, bool& ok) {
  ok = true;
  if (url.rfind("http://", 0) != 0) return url;
  size_t start = 7, end = url.find_first_of(":/", start);
  std::string host = url.substr(start, end == std::string::npos ? end : end - start);
  uint32_t ip = resolve(host);
  if (!ip) return ok = false, url;
  int port = end != std::string::npos && url[end] == ':' ? atoi(url.c_str() + end + 1) : 80;
  ok = prepareRoute(ip, port);
  char b[16];
  inet_ntoa_r(ip, b, sizeof b);
  return "http://" + std::string(b) + (end == std::string::npos ? "" : url.substr(end));
}

// Only the map uses this, from one task. The connection stays open between tiles,
// because a new TLS handshake for each of them would take longer than the download.
bool httpGet(const std::string& url, std::vector<uint8_t>& out) {
  static constexpr size_t kLimit = 512 * 1024;
  static esp_http_client_handle_t h = nullptr;
  static std::string openHost;
  bool ok;
  std::string u = routeUrl(url, ok);
  if (!ok) return false;
  size_t slash = u.find('/', u.find("//") + 2);
  std::string host = u.substr(0, slash);
  if (h && host != openHost) {
    esp_http_client_cleanup(h);
    h = nullptr;
  }
  for (int attempt = 0; attempt < 2; attempt++) {
    bool reused = h != nullptr;
    out.clear();
    if (!h) {
      esp_http_client_config_t c = {};
      c.url = u.c_str();
      c.timeout_ms = 10000;
      c.crt_bundle_attach = esp_crt_bundle_attach;
      c.user_agent = kUserAgent;
      c.buffer_size = 4096;
      c.keep_alive_enable = true;
      c.event_handler = [](esp_http_client_event_t* e) {
        auto* v = (std::vector<uint8_t>*)e->user_data;
        if (e->event_id == HTTP_EVENT_ON_DATA && v && v->size() + e->data_len <= kLimit)
          v->insert(v->end(), (uint8_t*)e->data, (uint8_t*)e->data + e->data_len);
        return ESP_OK;
      };
      h = esp_http_client_init(&c);
      if (!h) return false;
      openHost = host;
    } else {
      esp_http_client_set_url(h, u.c_str());
    }
    esp_http_client_set_user_data(h, &out);
    esp_err_t err = esp_http_client_perform(h);
    int status = esp_http_client_get_status_code(h);
    esp_http_client_set_user_data(h, nullptr);
    if (err == ESP_OK) return status == 200;
    esp_http_client_cleanup(h);
    h = nullptr;
    if (!reused) break;  // a kept connection may have been closed by the server: try once more
  }
  return false;
}
}  // namespace plat
