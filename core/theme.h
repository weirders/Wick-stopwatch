// All colours in one place, so a new look only touches this file and avatar.cpp.
#pragma once
#include <cstdint>
namespace theme {
// The colours of the whole watch.
constexpr uint32_t bg = 0x000000, ink = 0x1D1019, card = 0x2A1C27, cardOn = 0x4A3518, line = 0x4B3846;
constexpr uint32_t text = 0xFFF6EA, dim = 0xB3A3A8, faint = 0x74626C;
constexpr uint32_t accent = 0xFFD95C;  // lights, selection
constexpr uint32_t warn = 0xFF9D2E, bad = 0xF0415E, info = 0x8FD3EE;
constexpr uint32_t claude = 0xE8793F, hermes = 0x7FA3F0;  // hermes is lightened to stay readable as text
constexpr uint32_t people[] = {0x6CB4FF, 0xFF8AC0, 0x8FE07A, 0xFFC24B, 0xB79BFF, 0x5FE0D8};
}  // namespace theme
