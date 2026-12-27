#pragma once
#include <cstddef>
#include <cstdint>

// Cuts the silence off both ends of a recording and brings every voice to the same, high loudness, near or far. Returns how many samples are left, moved to
// the start. 0: there is no speech in it.
size_t trimSpeech(int16_t* s, size_t n, uint32_t rate);
