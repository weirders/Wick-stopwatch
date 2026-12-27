#include "net_world.h"

#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include <lwip/etharp.h>
#include <string.h>

static esp_netif_t* station() { return esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"); }
static netif* inside() {
  esp_netif_t* s = station();
  return s ? (netif*)esp_netif_get_netif_impl(s) : nullptr;
}

static struct : NetWorld {
  bool where(Place& p) override {
    esp_netif_ip_info_t i;
    esp_netif_dns_info_t d;
    if (!station() || esp_netif_get_ip_info(station(), &i) != ESP_OK || !i.ip.addr) return false;
    p.ip = i.ip.addr, p.mask = i.netmask.addr, p.router = i.gw.addr;
    p.dns = i.gw.addr;  // Tailscale may have its own name server, but this one knows the devices in the house
    if (esp_netif_get_dns_info(station(), ESP_NETIF_DNS_MAIN, &d) == ESP_OK && d.ip.type == ESP_IPADDR_TYPE_V4 && ((d.ip.u_addr.ip4.addr ^ p.ip) & p.mask) == 0) p.dns = d.ip.u_addr.ip4.addr;
    return esp_netif_get_mac(station(), p.mac) == ESP_OK;
  }
  // The list of neighbours belongs to the task of lwIP.
  void ask(const uint32_t* ips, int n) override {
    struct Ask { const uint32_t* ips; int n; } a = {ips, n};
    esp_netif_tcpip_exec([](void* p) -> esp_err_t {
      auto& a = *(Ask*)p;
      if (netif* s = inside())
        for (int i = 0; i < a.n; i++) {
          const ip4_addr_t ip = {a.ips[i]};
          etharp_request(s, &ip);
        }
      return ESP_OK;
    }, &a);
  }
  bool answered(uint32_t ip, uint8_t mac[6]) override {
    struct Look { uint32_t ip; uint8_t* mac; bool found; } l = {ip, mac, false};
    esp_netif_tcpip_exec([](void* p) -> esp_err_t {
      auto& l = *(Look*)p;
      const ip4_addr_t ip = {l.ip};
      eth_addr* m = nullptr;
      const ip4_addr_t* at = nullptr;
      if (netif* s = inside(); s && etharp_find_addr(s, &ip, &m, &at) >= 0 && m) memcpy(l.mac, m->addr, 6), l.found = true;
      return ESP_OK;
    }, &l);
    return l.found;
  }
} world;

NetWorld& netWorld() { return world; }
