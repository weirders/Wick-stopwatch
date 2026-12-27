#include "pet.h"

#include <math.h>
#include <string.h>

namespace {
constexpr int64_t kDay = 86400;
constexpr int kNightFrom = 23, kNightTo = 7;  // he sleeps, and needs nothing
constexpr float kPerHour[3] = {4.5f, 6.0f, 5.0f};  // food, fun, love: about a day until he asks for something
constexpr float kLowest = 15, kAsks = 30;     // no need ever drops below the first
constexpr uint32_t kSaveEveryMs = 30 * 60 * 1000;
constexpr int kLevels[4] = {8, 35, 90, 200};  // friendship points
constexpr int kPointsPerDay = 12;             // so that friendship takes days, not one evening

float clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
bool isNight(int hour) { return hour >= kNightFrom || hour < kNightTo; }

uint8_t checksum(PetSave s) {
  s.check = 0;
  uint8_t bytes[sizeof s], sum = 0x5A;
  memcpy(bytes, &s, sizeof s);
  for (uint8_t b : bytes) sum = (uint8_t)((sum << 1 | sum >> 7) ^ b);
  return sum;
}

// Things to do when nothing is the matter. Friends get to see more of them.
struct Pastime { Clip clip; int8_t level; Nature likes; const char* says; };
constexpr Pastime pastimes[] = {
    {Clip::Look, 0, Nature::Little, ""},
    {Clip::Whistle, 0, Nature::Little, ""},
    {Clip::Read, 0, Nature::Little, ""},
    {Clip::Sneeze, 0, Nature::Little, "Where did I go?"},
    {Clip::Dance, 0, Nature::Playful, ""},
    {Clip::Juggle, 1, Nature::Playful, ""},
    {Clip::MothFriend, 1, Nature::Playful, ""},
    {Clip::Melt, 1, Nature::Cuddly, "Bit warm in here"},
    {Clip::EatHoney, 2, Nature::Foodie, "You saw nothing"},
    {Clip::Music, 2, Nature::Playful, ""},
    {Clip::Hello, 2, Nature::Cuddly, ""},
    {Clip::Magic, 3, Nature::Playful, "Ta-daa"},
    {Clip::Love, 3, Nature::Cuddly, ""},
    {Clip::EatMarshmallow, 4, Nature::Foodie, "Saved you half. Oh."},
};
constexpr int kPastimes = sizeof pastimes / sizeof pastimes[0];
}  // namespace

uint32_t Pet::random(uint32_t n) {
  rng_ ^= rng_ << 13, rng_ ^= rng_ >> 17, rng_ ^= rng_ << 5;
  return n ? rng_ % n : rng_;
}

void Pet::begin(const PetSave* saved) {
  *this = Pet();
  if (saved && saved->version == PetSave::kVersion && saved->check == checksum(*saved) && saved->favourite < 3) {
    save_ = *saved;
    for (int i = 0; i < 3; i++) need_[i] = clamp(save_.need[i] / 100.0f, kLowest, 100);
  } else {
    save_.version = PetSave::kVersion;
    firstDay_ = true;
  }
  rng_ = save_.seed ? save_.seed : 1;
}

PetSave Pet::save() {
  for (int i = 0; i < 3; i++) save_.need[i] = (uint16_t)(need_[i] * 100);
  save_.seed = rng_;
  save_.check = checksum(save_);
  wantsSave_ = false;
  savedAt_ = ms_;
  return save_;
}

// ---- Time ------------------------------------------------------------------------------------

void Pet::live(const PetWorld& w) {
  if (w.epoch <= 0) return;
  if (!save_.born) {  // the first moment with a clock is his birthday
    save_.born = save_.last = w.epoch;
    save_.birthDay = (uint8_t)w.day, save_.birthMonth = (uint8_t)w.month;
    rng_ = (uint32_t)w.epoch * 2654435761u ^ (w.ms + 1);
    if (!rng_) rng_ = 1;
    save_.favourite = (uint8_t)random(3);
    wantsSave_ = true;
    return;
  }
  int64_t gone = w.epoch - save_.last;
  if (gone < 0) {  // the clock was set back
    save_.last = w.epoch;
    return;
  }
  if (gone < 60) return;
  const int64_t local = w.hour * 3600 + w.minute * 60 - w.epoch % kDay;  // from epoch to local time of day
  const int64_t from = save_.last;
  if ((w.epoch + local) / kDay != (from + local) / kDay) save_.today = 0;
  if (gone > 20 * 3600) missed_ = true;
  const int64_t count = gone > 4 * kDay ? 4 * kDay : gone;  // by then every need is as low as it gets
  for (int64_t t = 0; t < count; t += 600) {
    const float hours = (count - t < 600 ? count - t : 600) / 3600.0f;
    const int hour = (int)(((w.epoch - count + t + local) % kDay + kDay) % kDay / 3600);
    if (isNight(hour)) continue;
    for (int i = 0; i < 3; i++) need_[i] = clamp(need_[i] - kPerHour[i] * hours, kLowest, 100);
  }
  // The watch on its cable is a meal for him too.
  if (w.plugged && need_[0] < 70) need_[0] = clamp(need_[0] + 12.0f * (gone < 3600 ? gone : 3600) / 3600, 0, 70);
  save_.last = w.epoch;
}

void Pet::tick(const PetWorld& w) {
  const bool usedToBePlugged = w_.plugged;
  ms_ = w.ms;
  live(w);
  w_ = w;
  night_ = w.epoch > 0 && isNight(w.hour);
  if (asleep() != wasAsleep_) {
    wasAsleep_ = !wasAsleep_;
    if (!stroking_) clipMs_ = 0;
  }
  if (!started_) {
    started_ = true;
    savedAt_ = ms_;
    touchedAt_ = ms_ - kAwakeMs + 6000;  // at night he looks up for a moment
    play(Clip::Hello);
    if (firstDay_) say("Hi! I'm Wick.", 8000);
  } else if (w.plugged && !usedToBePlugged && !asleep()) {
    say("Mmm, dinner");
  }
  if (missed_ && !night_ && w.screenOn && room_ == Room::Closed) {
    missed_ = false;
    play(Clip::MissedYou);
    say("There you are!", 6000);
  }
  if (ms_ - savedAt_ > kSaveEveryMs) wantsSave_ = true;
  if (stroking_ && ms_ - strokeAt_ > 1100) {
    stroking_ = false;
    clipMs_ = 0;
  }
  if (room_ == Room::Game && !gameLeft(ms_)) endGame();
  if (!stroking_ && ms_ - clipAt_ >= clipMs_) choose();
}

// ---- What he does ----------------------------------------------------------------------------

void Pet::play(Clip c, int rounds) {
  clip_ = c;
  clipAt_ = ms_;
  clipMs_ = wickInfo(c).ms * rounds;
}

void Pet::say(const char* s, uint32_t ms) {
  line_ = s;
  lineAt_ = ms_;
  lineMs_ = ms;
}

const char* Pet::line() const { return ms_ - lineAt_ < lineMs_ ? line_ : ""; }

void Pet::choose() {
  if (room_ == Room::Game) return play(Clip::MothWatch);
  if (asleep() && room_ == Room::Closed) return play(Clip::Asleep);
  if (night_) return play(Clip::Sleepy);
  if (active(sulkAt_, kSulkMs)) return play(Clip::Sulk);
  sulkAt_ = 0;
  // Quiet and busy moments take turns, so that he never becomes restless next to the clock.
  if (turn_++ % 2 == 0) return play(Clip::Idle, 3);

  const bool birthday = save_.birthMonth == w_.month && save_.birthDay == w_.day && w_.epoch - save_.born > 300 * kDay;
  if (turn_ % 4 == 0 && w_.epoch > 0) {  // something that suits the day
    if (birthday) return play(Clip::Birthday, 2);
    if (w_.month == 12 && w_.day >= 24 && w_.day <= 26) return play(Clip::Christmas, 2);
    if (w_.month == 1 && w_.day == 1) return play(Clip::Fireworks, 3);
    if (w_.hour < 9) return play(Clip::Morning, 2);
  }
  int low = 0;
  for (int i = 1; i < 3; i++)
    if (need_[i] < need_[low]) low = i;
  if (need_[low] < kAsks && turn_ % 4 != 0) {
    static constexpr Clip asks[] = {Clip::Hungry, Clip::Bored, Clip::Sulk};
    return play(asks[low], low == 0 ? 2 : 1);
  }
  const Nature mine = nature();
  const int level = friendship();
  int total = 0;
  auto weight = [&](const Pastime& p) {
    if (p.level > level || p.clip == last_) return 0;
    return p.likes == Nature::Little ? 2 : p.likes == mine ? 6 : 2;
  };
  for (auto& p : pastimes) total += weight(p);
  int pick = (int)random(total);
  for (auto& p : pastimes) {
    pick -= weight(p);
    if (pick >= 0) continue;
    last_ = p.clip;
    play(p.clip, p.clip == Clip::Music || p.clip == Clip::Dance || p.clip == Clip::Juggle ? 2 : 1);
    if (p.says[0] && random(3) == 0) say(p.says);
    return;
  }
  static_assert(kPastimes > 1);
}

int Pet::friendship() const {
  int n = 0;
  while (n < 4 && save_.friendship >= kLevels[n]) n++;
  return n;
}

Nature Pet::nature() const {
  const int total = save_.cared[0] + save_.cared[1] + save_.cared[2];
  for (int i = 0; i < 3; i++)
    if (total >= 12 && save_.cared[i] * 100 > total * 45) return (Nature)(i + 1);
  return Nature::Little;
}

int Pet::days() const {
  if (!save_.born || w_.epoch < save_.born) return 1;
  const int64_t local = w_.hour * 3600 + w_.minute * 60 - w_.epoch % kDay;
  return (int)((w_.epoch + local) / kDay - (save_.born + local) / kDay) + 1;
}

// ---- Care ------------------------------------------------------------------------------------

void Pet::give(Need n, float amount) {
  const float before = need_[(int)n];
  need_[(int)n] = clamp(before + amount, 0, 100);
  if (before > 90) return;  // spoiling him is fine, but makes no better friends
  static constexpr int kind[3] = {2, 1, 0};  // Food, Fun, Love -> stroked, played, fed
  uint16_t& cared = save_.cared[kind[(int)n]];
  if (cared < 60000) cared++;
  if (save_.today >= kPointsPerDay || save_.friendship > 60000) return;
  const int level = friendship();
  save_.today++;
  save_.friendship++;
  wantsSave_ = true;
  if (friendship() > level) {
    play(Clip::Friends);
    say("We are better friends now", 6000);
  }
}

void Pet::feed(Snack s) {
  room_ = Room::Needs;
  if (need_[0] > 92) {
    play(Clip::Full);
    return say("Full to the brim");
  }
  save_.sameSnack = save_.lastSnack == (uint8_t)s + 1 ? (uint8_t)(save_.sameSnack < 9 ? save_.sameSnack + 1 : 9) : 0;
  save_.lastSnack = (uint8_t)s + 1;
  const bool loves = s == favourite();
  static constexpr Clip eats[] = {Clip::EatMarshmallow, Clip::EatHoney, Clip::EatMatch};
  const int level = friendship();
  play(eats[(int)s]);
  give(Need::Food, loves ? 40 : 30);
  if (friendship() > level) return;
  if (loves) {
    say(save_.knowsFavourite ? "Best snack there is" : "This is my favourite!", 6000);
    save_.knowsFavourite = 1;
    need_[2] = clamp(need_[2] + 6, 0, 100);
  } else if (save_.sameSnack >= 2) {
    say("This one again? Fine.");
  } else {
    static const char* const says[] = {"Toasted it myself", "Tastes like family", "Spicy! SPICY!"};
    say(says[(int)s]);
  }
}

void Pet::event(PetEvent e, int x, int y) {
  const bool wasAsleep = asleep();
  switch (e) {
    case PetEvent::Tap:
      if (roomOpen() && !(room_ == Room::Needs && hypotf(x - 233.0f, y - 165.0f) < 95)) return tapRoom(x, y);
      pokes_ = pokedAt_ && ms_ - pokedAt_ < 2500 ? pokes_ + 1 : 1;
      pokedAt_ = ms_;
      touchedAt_ = ms_;
      if (wasAsleep) {
        wasAsleep_ = false;
        play(Clip::Wake);
        return say("Is it morning?");
      }
      if (active(sulkAt_, kSulkMs)) return say("Stroke me first");
      if (pokes_ >= 7) {
        pokes_ = 0;
        sulkAt_ = ms_;
        play(Clip::Annoyed);
        return say("That is enough now");
      }
      if (pokes_ == 1 && need_[1] > 50 && random(4) == 0) return play(Clip::Hello);
      play(pokes_ == 4 ? Clip::Sneeze : Clip::Poked);
      need_[1] = clamp(need_[1] + 1, 0, 100);
      if (pokes_ == 3) say("Hihi, stop it");
      return;

    case PetEvent::Stroke: {
      if (room_ == Room::Game || room_ == Room::Snacks) return;
      if (!strokeAt_ || ms_ - strokeAt_ > 700) strokeX_ = x, strokeDir_ = strokeTurns_ = 0, strokeSince_ = ms_;
      strokeAt_ = ms_;
      const int dx = x - strokeX_, dir = dx > 0 ? 1 : -1;
      if (strokeDir_ == dir || !strokeDir_) {
        if (strokeDir_ || dx > 14 || dx < -14) strokeX_ = x, strokeDir_ = dir;
      } else if (dx > 14 || dx < -14) {  // back again: that is stroking, a swipe goes one way
        strokeX_ = x, strokeDir_ = dir;
        strokeTurns_++;
        turnAt_ = ms_;
        if (wasAsleep) {
          stroking_ = true;  // he goes on sleeping
          say("Mmm...");
        } else {
          touchedAt_ = ms_;
          if (!stroking_) {
            stroking_ = true;
            const int level = friendship();
            sulkAt_ = 0;
            play(Clip::Petted);
            give(Need::Love, 10);
            if (friendship() > level) return;
            static const char* const says[] = {"That's the spot", "Purr. Can candles purr?", "Careful, warm on top"};
            say(says[random(3)]);
          }
        }
        need_[2] = clamp(need_[2] + 3, 0, 100);
        if (clip_ == Clip::Friends && ms_ - clipAt_ > clipMs_) play(Clip::Petted);
      }
      return;
    }

    case PetEvent::Hold:
      touchedAt_ = ms_;
      if (roomOpen()) return;
      room_ = Room::Needs;
      play(night_ ? Clip::Sleepy : Clip::Hello);
      return say("", 0);

    case PetEvent::Woke:
      if (missed_) return;
      touchedAt_ = ms_ - kAwakeMs + 6000;
      return play(night_ ? Clip::Sleepy : Clip::Hello);

    case PetEvent::Lap: return play(Clip::Lap);
    default: break;
  }
  // The rest happens around him. He notices, now and then has an opinion, and goes on with his day.
  if (wasAsleep || roomOpen()) return;
  switch (e) {
    case PetEvent::MessageSent:
      if (random(3) == 0) say("Tell them I said hi");
      break;
    case PetEvent::AnswerCame:
      need_[1] = clamp(need_[1] + 2, 0, 100);
      break;
    case PetEvent::LightSwitched: {
      static const char* const says[] = {"I glow better", "Lamps. No personality.", "Mine flickers nicer"};
      if (random(4) == 0) say(says[random(3)]);
      break;
    }
    case PetEvent::SomeoneHome:
      need_[2] = clamp(need_[2] + 8, 0, 100);
      break;
    default: break;
  }
}

// ---- His own screen --------------------------------------------------------------------------

void Pet::closeRoom() {
  if (room_ == Room::Game && caught_) endGame();
  room_ = Room::Closed;
  clipMs_ = 0;
  wantsSave_ = true;
}

const char* Pet::roomLine() const {
  if (line()[0]) return line();
  if (room_ == Room::Snacks) return "What's for dinner?";
  if (night_) return "Five more minutes";
  if (active(sulkAt_, kSulkMs)) return "Hmpf";
  int low = 0;
  for (int i = 1; i < 3; i++)
    if (need_[i] < need_[low]) low = i;
  if (need_[low] < kAsks) {
    static const char* const asks[] = {"I could eat a candlestick", "Moths! Let's find moths!", "Nobody strokes a candle"};
    return asks[low];
  }
  if (need_[low] < 60) {
    static const char* const asks[] = {"A snack would be nice", "Shall we play?", "Stroke me, I'm warm"};
    return asks[low];
  }
  return "All wax, no worries";
}

void Pet::tapRoom(int x, int y) {
  touchedAt_ = ms_;
  if (room_ == Room::Game) {
    float mx, my;
    moth(ms_, mx, my);
    if (hypotf(x - mx, y - my) > 62) return;
    caught_++;
    if (save_.moths < 60000) save_.moths++;
    mothAt_ = ms_;
    mothSeed_ = random(628) / 100.0f;
    if (caught_ >= kMoths) endGame();
    return;
  }
  if (y < 62) return room_ == Room::Snacks ? (void)(room_ = Room::Needs) : closeRoom();
  int hit = -1;
  for (int i = 0; i < 3; i++)
    if (hypotf(x - kButtonX[i], y - kButtonY[i]) < kButtonR + 12) hit = i;
  if (room_ == Room::Snacks) {
    if (hit < 0) room_ = Room::Needs;
    else feed((Snack)hit);
  } else if (hit == 0) {
    room_ = Room::Snacks;
  } else if (hit == 1) {
    if (active(sulkAt_, kSulkMs)) return say("Stroke me first");
    room_ = Room::Game;
    gameAt_ = mothAt_ = ms_;
    caught_ = 0;
    mothSeed_ = random(628) / 100.0f;
    play(Clip::MothWatch);
  } else if (hit == 2) {
    say("Rub me, side to side");
  }
}

uint32_t Pet::gameLeft(uint32_t ms) const { return ms - gameAt_ < kGameMs ? kGameMs - (ms - gameAt_) : 0; }

// A flutter around the middle of the screen, faster after every catch. It starts at the edge.
void Pet::moth(uint32_t ms, float& x, float& y) const {
  const float t = (ms - mothAt_) / 1000.0f, speed = 0.9f + 0.16f * caught_;
  const float a = mothSeed_ + t * speed, in = t < 0.8f ? 1.6f - 0.75f * t : 1;
  x = 233 + in * (130 * sinf(a * 1.1f) + 32 * sinf(a * 3.7f + 1));
  y = 225 + in * (105 * cosf(a * 0.8f) + 28 * sinf(a * 4.3f));
}

void Pet::endGame() {
  room_ = Room::Needs;
  if (!caught_) {
    need_[1] = clamp(need_[1] + 8, 0, 100);
    play(Clip::MothFriend);
    return say("Fast little things");
  }
  const int level = friendship();
  play(Clip::MothCaught);
  give(Need::Fun, 10.0f + 7 * caught_);
  if (friendship() > level) return;
  say(caught_ >= kMoths ? "All of them! Now shoo." : "I like the small one", 6000);
}
