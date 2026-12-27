// SHA-256 over several pieces, and HMAC-SHA256 as in RFC 2104.
#pragma once
#include <cstring>
#include <initializer_list>
#include <string_view>

#include "platform.h"

inline std::string_view piece(const void* p, size_t n) { return {(const char*)p, n}; }

inline bool sha256(std::initializer_list<std::string_view> parts, uint8_t out[32]) {
  plat::Sha* s = plat::shaBegin();
  for (auto& p : parts) plat::shaAdd(s, p.data(), p.size());
  return plat::shaEnd(s, out);
}

inline bool hmac(const uint8_t key[32], std::initializer_list<std::string_view> parts, uint8_t out[32]) {
  uint8_t pad[64], inner[32];
  auto start = [&](uint8_t with) {
    memset(pad, with, sizeof pad);
    for (int i = 0; i < 32; i++) pad[i] ^= key[i];
    plat::Sha* s = plat::shaBegin();
    plat::shaAdd(s, pad, sizeof pad);
    return s;
  };
  plat::Sha* s = start(0x36);
  for (auto& p : parts) plat::shaAdd(s, p.data(), p.size());
  if (!plat::shaEnd(s, inner)) return false;
  s = start(0x5c);
  plat::shaAdd(s, inner, sizeof inner);
  return plat::shaEnd(s, out);
}
