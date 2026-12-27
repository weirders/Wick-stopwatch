#include "app_link.h"

#include <string.h>

#include <algorithm>

#include "hmac.h"

using Guard = std::lock_guard<std::mutex>;

static constexpr size_t kLongest = 8192;          // from the app
static constexpr size_t kQueued = 40;             // more news than this is not kept
static constexpr uint32_t kFrameMs = 200;
static constexpr size_t kPixels = AppLink::kSide * AppLink::kSide, kSmall = kPixels * 2;
static constexpr int kAtOnce = 12;

static std::string_view text(const char* s) { return s; }

static void nonceOf(uint64_t count, uint8_t out[12]) {
  memset(out, 0, 12);
  for (int i = 0; i < 8; i++) out[11 - i] = count >> (8 * i);
}

// ---- From the radio --------------------------------------------------------------------------

void AppLink::opened() {
  Guard g(mutex_);
  inbox_.clear();
  inbox_.push_back({});
}

void AppLink::closed() { opened(); }  // either way everything starts anew

void AppLink::feed(const uint8_t* d, size_t n) {
  if (!n) return;
  Guard g(mutex_);
  if (inbox_.size() < 64) inbox_.push_back(Bytes(d, d + n));
}

// ---- For the screens -------------------------------------------------------------------------

AppLink::Phase AppLink::phase() const {
  switch (radio_.state()) {
    case AppRadio::State::Off: return Phase::Off;
    case AppRadio::State::Starting: return Phase::Starting;
    case AppRadio::State::Failed: return Phase::Failed;
    case AppRadio::State::Waiting: return Phase::Waiting;
    case AppRadio::State::Connected: return linked_ ? Phase::Connected : asking_ ? Phase::Asking : Phase::Waiting;
  }
  return Phase::Off;
}

std::string AppLink::name() const {
  Guard g(mutex_);
  return name_;
}

void AppLink::answer(bool yes) { said_ = yes ? 1 : -1; }

int AppLink::peers() const {
  Guard g(mutex_);
  return save_.count;
}

void AppLink::forget() {
  {
    Guard g(mutex_);
    save_ = {Save::kMagic, 0, {}};
    saveIt_ = true;
  }
  lose();
}

bool AppLink::takeSave(Save& s) {
  Guard g(mutex_);
  if (!saveIt_) return false;
  saveIt_ = false;
  s = save_;
  return true;
}

void AppLink::restore(const Save& s) {
  Guard g(mutex_);
  if (s.magic == Save::kMagic && s.count <= kPeers) save_ = s;
}

bool AppLink::command(std::string& json) {
  Guard g(mutex_);
  if (commands_.empty()) return false;
  json = std::move(commands_.front());
  commands_.pop_front();
  return true;
}

void AppLink::tell(std::string json) {
  if (!linked_) return;
  Guard g(mutex_);
  if (news_.size() < kQueued) news_.push_back(std::move(json));
}

void AppLink::state(std::string json) {
  Guard g(mutex_);
  state_ = std::move(json);
}

uint16_t* AppLink::frame() {
  if (!linked_ || !watched_ || ready_ || plat::ms() - frameAt_ < kFrameMs) return nullptr;
  if (!frame_) frame_ = (uint16_t*)plat::bigMemory(kPixels * 2);
  return frame_;
}

void AppLink::frameReady() {
  frameAt_ = plat::ms();
  ready_ = true;
}

// ---- The task --------------------------------------------------------------------------------

void AppLink::run() {
  for (;;) {
    step();
    const auto s = radio_.state();
    plat::sleepMs(s == AppRadio::State::Connected ? 8 : s == AppRadio::State::Off ? 300 : 50);
  }
}

void AppLink::reset() {
  linked_ = asking_ = watched_ = ready_ = false;
  code_ = said_ = 0;
  if (ecdh_) plat::ecdhEnd(ecdh_, nullptr, nullptr);
  ecdh_ = nullptr;
  in_.clear(), out_.clear(), theirs_.clear();
  sent_ = 0;
  inCount_ = outCount_ = 0;
  key_ = true;
  memset(keyIn_, 0, sizeof keyIn_), memset(keyOut_, 0, sizeof keyOut_), memset(secret_, 0, sizeof secret_);
  Guard g(mutex_);
  commands_.clear(), news_.clear(), state_.clear(), name_.clear();
}

void AppLink::step() {
  for (;;) {
    Bytes p;
    {
      Guard g(mutex_);
      if (inbox_.empty()) break;
      p = std::move(inbox_.front());
      inbox_.pop_front();
    }
    if (p.empty()) {
      reset();
      continue;
    }
    if (p[0] & 1) in_.clear();
    if (in_.size() + p.size() > kLongest) {
      lose();
      continue;
    }
    in_.insert(in_.end(), p.begin() + 1, p.end());
    if (p[0] & 2 && !in_.empty()) take(in_), in_.clear();
  }
  if (const int said = asking_ ? said_.exchange(0) : 0) {
    asking_ = false;
    if (said < 0) {
      queue('N', {});
    } else {
      // What the two keep: the key that belongs to this pair, and who it is.
      const uint8_t* r = theirs_.data() + 1;
      uint8_t key[32];
      hmac(secret_, {text("wick long"), piece(r, 65), piece(ourKey_, 65)}, key);
      {
        Guard g(mutex_);
        int at = -1;
        for (uint32_t i = 0; i < save_.count; i++)
          if (!memcmp(save_.peer[i].id, r + 81, 8)) at = i;
        if (at < 0 && save_.count == kPeers) {  // the oldest makes room
          memmove(&save_.peer[0], &save_.peer[1], sizeof save_.peer[0] * (kPeers - 1));
          at = kPeers - 1;
        }
        if (at < 0) at = save_.count++;
        auto& peer = save_.peer[at];
        peer = {};
        memcpy(peer.id, r + 81, 8);
        memcpy(peer.key, key, 32);
        size_t n = std::min(theirs_.size() - 90, sizeof peer.name - 1);
        memcpy(peer.name, r + 89, n);
        name_ = peer.name;
        saveIt_ = true;
      }
      queue('Y', {});
      welcome(r + 65, ourNonce_, key);
    }
  }
  if (radio_.state() != AppRadio::State::Connected) return;
  if (out_.empty()) next();
  pump();
}

void AppLink::welcome(const uint8_t nonceA[16], const uint8_t nonceW[16], const uint8_t key[32]) {
  hmac(key, {text("app"), piece(nonceA, 16), piece(nonceW, 16)}, keyIn_);
  hmac(key, {text("watch"), piece(nonceA, 16), piece(nonceW, 16)}, keyOut_);
  inCount_ = outCount_ = 0;
  linked_ = true;
}

void AppLink::take(const Bytes& m) {
  const uint8_t* d = m.data() + 1;
  const size_t n = m.size() - 1;
  if (m[0] == 'E' && linked_) {
    uint8_t nonce[12];
    nonceOf(inCount_++, nonce);
    if (n <= 16) return lose();
    plain_.resize(n - 16);
    if (!plat::unseal(keyIn_, nonce, d, n, plain_.data())) return lose();
    if (plain_[0] != 'J') return;
    Guard g(mutex_);
    if (commands_.size() < 100) commands_.emplace_back((const char*)plain_.data() + 1, plain_.size() - 1);
  } else if (linked_) {
    lose();
  } else if (m[0] == 'H' && n == 24) {
    uint8_t key[32];
    bool known = false;
    {
      Guard g(mutex_);
      for (uint32_t i = 0; i < save_.count && !known; i++)
        if (!memcmp(save_.peer[i].id, d, 8)) known = true, memcpy(key, save_.peer[i].key, 32), name_ = save_.peer[i].name;
    }
    if (!known) return queue('U', {});
    plat::randomBytes(ourNonce_, sizeof ourNonce_);
    queue('K', {piece(ourNonce_, 16)});
    welcome(d + 8, ourNonce_, key);
  } else if (m[0] == 'P' && n == 32) {
    if (!open_ || asking_) return queue('N', {});
    if (ecdh_) plat::ecdhEnd(ecdh_, nullptr, nullptr);
    ecdh_ = plat::ecdhBegin(ourKey_);
    if (!ecdh_) return queue('N', {});
    memcpy(hash_, d, 32);
    plat::randomBytes(ourNonce_, sizeof ourNonce_);
    queue('Q', {piece(ourKey_, 65), piece(ourNonce_, 16)});
  } else if (m[0] == 'R' && n >= 89 && ecdh_) {
    uint8_t h[32];
    const bool same = sha256({piece(d, n)}, h) && !memcmp(h, hash_, 32);
    const bool ok = plat::ecdhEnd(ecdh_, same ? d : nullptr, secret_);
    ecdh_ = nullptr;
    if (!ok || !open_) return queue('N', {});
    sha256({text("wick code"), piece(hash_, 32), piece(ourKey_, 65), piece(ourNonce_, 16)}, h);
    theirs_ = m;
    {
      Guard g(mutex_);
      name_.assign((const char*)d + 89, std::min<size_t>(n - 89, 23));
    }
    said_ = 0;
    code_ = ((uint32_t)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3]) % 1000000;
    asking_ = true;
  }
}

void AppLink::queue(char kind, std::initializer_list<std::string_view> parts) {
  Bytes b{(uint8_t)kind};
  for (auto& p : parts) b.insert(b.end(), p.begin(), p.end());
  out_.push_back(std::move(b));
}

void AppLink::sealed(char kind, const std::string& body) {
  plain_.resize(body.size() + 1);
  plain_[0] = kind;
  memcpy(plain_.data() + 1, body.data(), body.size());
  Bytes b(plain_.size() + 17);
  b[0] = 'E';
  uint8_t nonce[12];
  nonceOf(outCount_++, nonce);
  if (!plat::seal(keyOut_, nonce, plain_.data(), plain_.size(), b.data() + 1)) return lose();
  out_.push_back(std::move(b));
}

// A picture has the colours of the screen, two bytes for each dot. Only what changed since the last one is not zero, and that
// is made smaller.
void AppLink::next() {
  if (!linked_) return;
  std::string s;
  {
    Guard g(mutex_);
    if (!news_.empty()) s = std::move(news_.front()), news_.pop_front();
    else s = std::move(state_), state_.clear();
  }
  if (!s.empty()) return sealed('J', s);
  if (!watched_) {
    key_ = true;
    ready_ = false;
    return;
  }
  if (!ready_) return;
  if (!shown_) shown_ = (uint16_t*)plat::bigMemory(kPixels * 2);
  if (!small_) small_ = (uint8_t*)plat::bigMemory(kSmall);
  if (!shown_ || !small_) return;
  if (key_) memset(shown_, 0, kPixels * 2);
  bool any = key_;
  for (size_t i = 0; i < kPixels; i++) {
    const uint16_t was = shown_[i];
    shown_[i] = frame_[i];
    frame_[i] ^= was;
    any |= frame_[i];
  }
  if (any) {
    const size_t n = plat::deflate((const uint8_t*)frame_, kPixels * 2, small_, kSmall);
    if (n) {
      std::string p;
      p.reserve(n + 5);
      p += (char)key_;
      for (int v : {kSide, kSide}) p += (char)(v & 255), p += (char)(v >> 8);
      p.append((const char*)small_, n);
      sealed('P', p);
      key_ = false;
    } else {
      key_ = true;
    }
  }
  ready_ = false;
}

void AppLink::pump() {
  const size_t most = radio_.packet();
  if (most < 20) return;
  Bytes p;
  for (int i = 0; i < kAtOnce && !out_.empty(); i++) {
    const Bytes& m = out_.front();
    const size_t n = std::min(most - 1, m.size() - sent_);
    p.assign(1, (sent_ ? 0 : 1) | (sent_ + n == m.size() ? 2 : 0));
    p.insert(p.end(), m.begin() + sent_, m.begin() + sent_ + n);
    if (!radio_.send(p.data(), p.size())) return;
    sent_ += n;
    if (sent_ == m.size()) out_.pop_front(), sent_ = 0;
  }
}
