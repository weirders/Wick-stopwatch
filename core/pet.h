// Wick as a small pet: what he needs, what he likes and what he does by himself. No drawing, no hardware, no allocation.
// He is kind company: he can sulk for a moment, but he never gets ill, dies, vibrates or asks for attention.
#pragma once
#include <cstdint>

#include "wick_player.h"

struct PetWorld {
  uint32_t ms = 0;        // running clock, the same one as in event()
  int64_t epoch = 0;      // seconds since 1970, 0 while the clock is not set
  int hour = 0, minute = 0, weekday = 0, day = 1, month = 1;  // local time
  int battery = -1;       // percent, -1: unknown
  bool charging = false, plugged = false, screenOn = true, online = true;
};

enum class PetEvent : uint8_t { Tap, Stroke, Hold, MessageSent, AnswerCame, LightSwitched, SomeoneHome, SomeoneLeft, Lap, Woke };
enum class Snack : uint8_t { Marshmallow, Honey, Match };
enum class Need : uint8_t { Food, Fun, Love };
enum class Nature : uint8_t { Little, Cuddly, Playful, Foodie };  // grows out of how he is cared for

// What survives a restart. The layout is fixed: give changes a new version.
struct PetSave {
  static constexpr uint8_t kVersion = 1;
  uint8_t version = 0, check = 0;
  uint8_t birthDay = 0, birthMonth = 0;
  uint32_t seed = 0;
  int64_t born = 0, last = 0;             // epoch
  uint16_t need[3] = {0, 0, 0};           // 0..10000
  uint16_t cared[3] = {0, 0, 0};          // times stroked, played, fed
  uint16_t friendship = 0, moths = 0;
  uint16_t today = 0;                     // friendship earned on this day
  uint8_t favourite = 0, lastSnack = 0, sameSnack = 0, knowsFavourite = 0;
  uint8_t greeted = 0, spare[17] = {};    // greeted: month * 31 + day of the last birthday party, cut to a byte
};
static_assert(sizeof(PetSave) == 64);

class Pet {
 public:
  void begin(const PetSave* saved);       // nullptr, or a save that is damaged: a new Wick
  void tick(const PetWorld& w);           // every picture, also while the clock page is hidden
  void event(PetEvent e, int x = 0, int y = 0);
  PetSave save();
  bool wantsSave() const { return wantsSave_; }

  // The clock page
  Clip clip() const { return clip_; }
  uint32_t clipAt() const { return clipAt_; }
  const char* line() const;               // a short remark after something happened, otherwise ""
  bool stroking() const { return stroking_; }  // the finger strokes him: do not change the page when it lets go

  // His own screen, drawn by pet_room.h. It opens with PetEvent::Hold and gets its taps as PetEvent::Tap.
  bool roomOpen() const { return room_ != Room::Closed; }
  void closeRoom();
  enum class Room : uint8_t { Closed, Needs, Snacks, Game };
  Room room() const { return room_; }
  float need(Need n) const { return need_[(int)n]; }  // 0..100
  int friendship() const;                 // 0..4
  Nature nature() const;
  int days() const;                       // the day of his birth is day 1
  const char* roomLine() const;
  void moth(uint32_t ms, float& x, float& y) const;  // during the game
  int caught() const { return caught_; }
  uint32_t gameLeft(uint32_t ms) const;   // ms
  bool knowsFavourite() const { return save_.knowsFavourite; }
  Snack favourite() const { return (Snack)save_.favourite; }

  static constexpr int kMoths = 5;
  static constexpr uint32_t kGameMs = 25000;
  static constexpr int kButtonX[3] = {113, 233, 353}, kButtonY[3] = {328, 354, 328}, kButtonR = 46;

 private:
  void live(const PetWorld& w);           // needs go down with the wall clock
  void choose();                          // the next thing to do
  void play(Clip c, int rounds = 1);
  void say(const char* s, uint32_t ms = 4500);
  void give(Need n, float amount);
  void feed(Snack s);
  void tapRoom(int x, int y);
  void endGame();
  bool asleep() const { return night_ && ms_ - touchedAt_ > kAwakeMs; }
  uint32_t random(uint32_t n);
  bool active(uint32_t since, uint32_t for_) const { return since && ms_ - since < for_; }

  static constexpr uint32_t kAwakeMs = 25000, kSulkMs = 20000;
  PetSave save_;
  PetWorld w_;
  float need_[3] = {80, 70, 70};
  uint32_t ms_ = 0, rng_ = 1;
  bool wantsSave_ = false, started_ = false, night_ = false, wasAsleep_ = false, missed_ = false, firstDay_ = false;
  uint32_t savedAt_ = 0, touchedAt_ = 0;

  Clip clip_ = Clip::Idle, last_ = Clip::Idle;
  uint32_t clipAt_ = 0, clipMs_ = 0;
  int turn_ = 0;
  const char* line_ = "";
  uint32_t lineAt_ = 0, lineMs_ = 0;

  int pokes_ = 0;
  uint32_t pokedAt_ = 0, sulkAt_ = 0;
  bool stroking_ = false;
  int strokeX_ = 0, strokeDir_ = 0, strokeTurns_ = 0;
  uint32_t strokeAt_ = 0, turnAt_ = 0, strokeSince_ = 0;

  Room room_ = Room::Closed;
  uint32_t gameAt_ = 0, mothAt_ = 0;
  int caught_ = 0;
  float mothSeed_ = 0;
};
