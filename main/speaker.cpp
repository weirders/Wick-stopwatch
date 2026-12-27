#include "speaker.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "platform.h"
#include "recorder.h"
#include "sound_trim.h"

static constexpr uint32_t kRate = 16000, kMaxSamples = kRate / 1000 * VoiceBox::kMaxMs;
static constexpr size_t kPlace = 256 * 1024, kSector = 4096;  // the first sector of a place only says what is in the others
static constexpr uint32_t kTailMs = 250;                      // it listens a little longer than the finger holds
static constexpr uint32_t kTryMs = 2500;                      // so long the speaker stays on after the slider was moved
static constexpr uint32_t kGapMs = 900;                       // between two times
static constexpr uint32_t kWakeMs = 4000;                     // a microphone that needs longer does not work
static_assert(kMaxSamples * 2 + kSector <= kPlace);

struct Label {
  static constexpr uint32_t kMagic = 0x56433031;
  uint32_t magic, samples;
};

static struct Box : VoiceBox {
  void record(int place, uint32_t backMs) override {
    if (now == State::Saving) return;
    hush();
    if (!memory()) return void(failure = true);
    recorder::on();
    inside = -1;
    where = place, count = 0, stopAt = 0, loud = 0;
    since = plat::ms();
    releasedAt = 0;
    if (recorder::ready()) {
      backMs = std::min<uint32_t>(backMs, 1500);
      firstAt = since - backMs;
      recorder::start(backMs);
      now = State::Recording;
    } else {
      now = State::Waking;
    }
  }
  void stopRecording(uint32_t at) override {
    if (now == State::Waking) now = State::Idle, failure = true;
    if (now == State::Recording && !stopAt) releasedAt = at, stopAt = std::max<uint32_t>(plat::ms() + kTailMs, 1);
  }
  void play(int place) override {
    if (trying) hush();
    if (now == State::Idle && load(place)) speak(State::Playing);
  }
  void ring(int place, bool message) override {
    if (trying) hush();
    if (now != State::Idle) return;
    if (!memory()) return;  // the buzzing goes on
    if (!message || !load(place)) chime();
    speak(State::Ringing);
  }
  void cancel() override {
    if (now == State::Waking || now == State::Recording) now = State::Idle;
  }
  void volume(int p) override {
    percent = std::clamp(p, 0, 100);
    M5.Speaker.setVolume(percent * 255 / 100);
  }
  // For the slider. A finger that moves it again and again hears whole sounds: one that plays is finished, at the new volume,
  // and then there is one more. The speaker stays on in between, because switching it on takes a while and can be heard.
  void sample() override {
    if (trying) {
      more = true;
      return;
    }
    if (now == State::Playing) hush();
    if (now != State::Idle || !memory()) return;
    chime(1);
    speak(State::Playing);
    trying = true;
  }
  void hush() override {
    if (now != State::Playing && now != State::Ringing) return;
    M5.Speaker.stop();
    M5.Speaker.end();
    now = State::Idle;
    trying = more = false;
  }
  State state() const override { return now; }
  uint32_t length() const override { return count * 1000 / kRate; }
  int level() const override { return loud; }
  int saved() override {
    const int p = done;
    done = -1;
    return p;
  }
  bool failed() override {
    const bool f = failure;
    failure = false;
    return f;
  }

  void work() {
    switch (now) {
      case State::Idle: break;
      case State::Waking:
        if (recorder::ready()) recorder::start(0), firstAt = plat::ms(), now = State::Recording;
        else if (plat::ms() - since > kWakeMs) now = State::Idle, failure = true;
        break;
      case State::Recording: listen(); break;
      case State::Saving: write(); break;
      case State::Playing:
        if (M5.Speaker.isPlaying() || plat::ms() - since <= 200) break;
        if (more) {
          more = false;
          M5.Speaker.playRaw(sound, count, kRate, false, 1, 0);
          since = plat::ms();
        } else if (!trying || plat::ms() - since > kTryMs) {
          hush();
        }
        break;
      case State::Ringing:
        if (M5.Speaker.isPlaying()) quietAt = 0;
        else if (!quietAt) quietAt = std::max<uint32_t>(plat::ms(), 1);
        else if (plat::ms() - quietAt > kGapMs) M5.Speaker.playRaw(sound, count, kRate, false, 1, 0), quietAt = 0;
        break;
    }
  }

 private:
  bool memory() {
    if (!sound) sound = (int16_t*)heap_caps_malloc(kMaxSamples * 2, MALLOC_CAP_SPIRAM);
    if (!store) store = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "assets");
    return sound;
  }

  void listen() {
    while (count < kMaxSamples) {
      const size_t n = recorder::read(sound + count, std::min<size_t>(kMaxSamples - count, 512));
      if (!n) break;
      int64_t sum = 0;
      for (size_t i = 0; i < n; i++) sum += (int64_t)sound[count + i] * sound[count + i];
      loud = std::min(100, (int)(sqrtf(sum / (float)n) / 8));
      count += n;
    }
    if (count < kMaxSamples && !(stopAt && (int32_t)(plat::ms() - stopAt) >= 0)) return;
    if (releasedAt) {
      const int32_t heard = (int32_t)(releasedAt - firstAt) - (int32_t)kBeforeReleaseMs;
      count = std::min<uint32_t>(count, std::max<int32_t>(heard, 0) * (kRate / 1000));
    }
    count = trimSpeech(sound, count, kRate);
    if (!count || !store || (size_t)(where + 1) * kPlace > store->size) {
      now = State::Idle, failure = true;
      return;
    }
    now = State::Saving;
    written = 0;
  }

  // One sector each time, because the whole watch stands still while the flash is busy. The label comes last, so a message
  // that was not finished does not count.
  void write() {
    const size_t start = where * kPlace, bytes = count * 2;
    bool ok = true;
    if (!written) ok = esp_partition_erase_range(store, start, kSector) == ESP_OK;
    const size_t at = written * kSector;
    if (ok && at < bytes) {
      ok = esp_partition_erase_range(store, start + kSector + at, kSector) == ESP_OK &&
           esp_partition_write(store, start + kSector + at, (uint8_t*)sound + at, std::min(kSector, bytes - at)) == ESP_OK;
      written++;
    } else if (ok) {
      const Label l = {Label::kMagic, count};
      ok = esp_partition_write(store, start, &l, sizeof l) == ESP_OK;
      now = State::Idle;
      if (ok) done = inside = where;
    }
    if (!ok) {
      plat::log("message: could not be written");
      now = State::Idle, failure = true;
    }
  }

  bool load(int place) {
    if (inside == place && count) return true;
    if (!memory() || !store) return false;
    Label l;
    const size_t start = place * kPlace;
    inside = -1;
    if (esp_partition_read(store, start, &l, sizeof l) != ESP_OK || l.magic != Label::kMagic || !l.samples || l.samples > kMaxSamples) return false;
    if (esp_partition_read(store, start + kSector, sound, l.samples * 2) != ESP_OK) return false;
    count = l.samples;
    inside = place;
    return true;
  }

  // Soft bells going up. Each tone is a pointer that turns a little for every sample, because the sine function for
  // each of them would keep the whole watch waiting for about a second.
  void chime(int bells = 3) {
    static constexpr float notes[] = {784, 988, 1319};
    const int each = kRate / 4, all = bells == 1 ? kRate / 2 : kRate * 3 / 2;
    const float fall = bells == 1 ? 9 : 5;
    memset(sound, 0, all * 2);
    const float fade = expf(-fall / kRate);
    for (int k = 0; k < bells; k++) {
      const float w = 2 * (float)M_PI * notes[k] / kRate;
      const float c1 = cosf(w) * fade, s1 = sinf(w) * fade, c2 = cosf(2 * w) * fade, s2 = sinf(2 * w) * fade;
      float x = 21000, y = 0, u = 7350, v = 0;
      for (int i = 0; i + k * each < all; i++) {
        const float at = sound[i + k * each] + (y + v) * std::min(1.0f, i / 80.0f);
        sound[i + k * each] = (int16_t)std::clamp(at, -32000.0f, 32000.0f);
        const float nx = x * c1 - y * s1, nu = u * c2 - v * s2;
        y = x * s1 + y * c1, x = nx;
        v = u * s2 + v * c2, u = nu;
      }
    }
    count = all;
    inside = -1;
  }

  void speak(State as) {
    recorder::off();
    M5.Speaker.setVolume(percent * 255 / 100);
    if (!M5.Speaker.begin()) plat::log("speaker: does not start");
    M5.Speaker.playRaw(sound, count, kRate, false, 1, 0);
    quietAt = 0;
    since = plat::ms();
    now = as;
  }

  State now = State::Idle;
  int16_t* sound = nullptr;
  const esp_partition_t* store = nullptr;
  uint32_t count = 0, since = 0, stopAt = 0, quietAt = 0;
  uint32_t firstAt = 0, releasedAt = 0;  // when the first sample was heard and the button came up
  int percent = 100;
  size_t written = 0;                    // sectors
  int where = 0, inside = -1, done = -1, loud = 0;
  bool failure = false;
  bool trying = false, more = false;     // the sound of the slider, and once again after this
} box;

VoiceBox& voiceBox() { return box; }
void voiceBoxWork() { box.work(); }
bool voiceBoxSpeaking() { return box.state() == VoiceBox::State::Playing || box.state() == VoiceBox::State::Ringing; }
