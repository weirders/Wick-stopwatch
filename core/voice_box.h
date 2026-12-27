// Short spoken messages for the timers: record one, keep it, play it. The real one is in main/voice_box.cpp, the simulator
// has a pretend one. Each timer has its own place for a message, given by its number.
#pragma once
#include <cstdint>

class VoiceBox {
 public:
  static constexpr uint32_t kMaxMs = 8000;
  enum class State : uint8_t {
    Idle,
    Waking,     // the microphone does not hear anything yet
    Recording,
    Saving,
    Playing,    // the message once, right after recording it or on request
    Ringing,    // again and again
  };

  virtual ~VoiceBox() = default;
  // A recording with the button leaves out its click. It is heard in the moment around the press and the release, and the
  // sound comes up to 0.05 s later than the button says.
  static constexpr uint32_t kAfterPressMs = 200, kBeforeReleaseMs = 80;
  virtual void record(int place, uint32_t backMs) = 0;  // backMs: how long ago it starts, 0 without the button
  // Keeps it, unless there is nothing in it. releasedAt: when the button came up, 0 without the button.
  virtual void stopRecording(uint32_t releasedAt = 0) = 0;
  virtual void play(int place) = 0;
  virtual void ring(int place, bool message) = 0;       // the message, or a chime when there is none
  virtual void cancel() = 0;                            // forgets this recording, the old message stays
  virtual void volume(int percent) = 0;
  virtual void sample() = 0;                            // a chime, to hear how loud it is
  virtual void hush() = 0;                              // ends playing and ringing
  virtual State state() const = 0;
  virtual uint32_t length() const = 0;                  // of the last recording, or of this one until now, in ms
  virtual int level() const = 0;                        // of the microphone, 0..100
  virtual int saved() = 0;                              // the place that just got a new message, once. -1: none
  virtual bool failed() = 0;                            // nothing was heard or it could not be kept, once
};
