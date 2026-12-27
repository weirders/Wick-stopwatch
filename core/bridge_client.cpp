#include "bridge_client.h"

#include <algorithm>

#include "platform.h"

static constexpr size_t kMaxAudio = 16000 * 2 * 30;  // only filled this far when the link stalls
static constexpr size_t kChunk = 4096;
static constexpr uint32_t kPingEveryMs = 25000, kSilenceLimitMs = 40000, kReadLimitMs = 25000;

using Lock = std::lock_guard<std::mutex>;

void BridgeClient::run(std::function<bool()> networkReady) {
  int backoff = 1000;
  for (;;) {
    if (!networkReady()) {
      plat::sleepMs(200);
      continue;
    }
    bool wasOnline = session();
    ws_.close();
    agents_.lost(Agent::Claude, denied_, ws_.why());
    {
      // A message or a permission must never go out minutes later.
      Lock l(outMutex_);
      out_.clear();
      audio_.clear();
      recording_ = false;
    }
    backoff = denied_ ? 60000 : wasOnline ? 1000 : std::min(backoff * 2, 20000);
    plat::sleepMs(backoff);
  }
}

bool BridgeClient::session() {
  online_ = denied_ = false;
  if (!ws_.connect({cfg_.bridgeHost, cfg_.bridgePort}, "/watch", 10000)) {
    plat::log("bridge: cannot reach %s:%d", cfg_.bridgeHost.c_str(), cfg_.bridgePort);
    return false;
  }
  {
    JsonDocument d;
    d["t"] = "hello";
    d["token"] = cfg_.bridgeToken;
    std::string s;
    serializeJson(d, s);
    ws_.sendText(s);
  }
  uint32_t lastRx = plat::ms(), lastPing = lastRx;
  std::string text;
  while (ws_.isOpen()) {
    bool recording;
    {
      Lock l(outMutex_);
      recording = recording_;
    }
    auto r = ws_.poll(text, recording ? 15 : 40);
    uint32_t now = plat::ms();
    if (r == WebSocket::Closed) break;
    if (r == WebSocket::Text) {
      lastRx = now;
      handle(text);
    }
    if (now - lastRx > kSilenceLimitMs) break;
    if (now - lastPing > kPingEveryMs) {
      lastPing = now;
      ws_.sendText("{\"t\":\"ping\"}");
    }
    agents_.checkReading(Agent::Claude, kReadLimitMs);

    std::vector<std::string> out;
    std::string chunk;
    bool end = false;
    {
      Lock l(outMutex_);
      out.swap(out_);
      size_t n = std::min(audio_.size(), kChunk);
      chunk = audio_.substr(0, n);
      audio_.erase(0, n);
      if (recording_ && ended_ && audio_.empty()) {
        end = true;
        recording_ = false;
      }
    }
    for (auto& s : out) ws_.sendText(s);  // holds "rec", so it goes before the sound
    if (!chunk.empty()) ws_.sendBinary((const uint8_t*)chunk.data(), chunk.size());
    if (end) ws_.sendText("{\"t\":\"rec_end\",\"n\":" + std::to_string(take_) + "}");
  }
  return online_;
}

void BridgeClient::post(JsonDocument& d) {
  std::string s;
  serializeJson(d, s);
  Lock l(outMutex_);
  if (out_.size() < 32) out_.push_back(std::move(s));
}

void BridgeClient::handle(const std::string& text) {
  JsonDocument d;
  if (deserializeJson(d, text)) {
    plat::log("bridge: could not read a message of %u bytes", (unsigned)text.size());
    return;
  }
  std::string t = d["t"] | "";
  if (t == "denied") {
    denied_ = true;
  } else if (t == "chats") {
    online_ = true;
    std::vector<Chat> chats;
    for (JsonObject c : d["chats"].as<JsonArray>()) chats.push_back({c["id"] | "", "Claude", c["title"] | "", c["busy"] | false});
    agents_.setChats(Agent::Claude, std::move(chats));
  } else if (t == "lines") {
    std::vector<ChatLine> lines;
    for (JsonObject x : d["lines"].as<JsonArray>()) lines.push_back({x["me"] | false, x["text"] | ""});
    agents_.setLines(d["chat"] | "", std::move(lines));
  } else if (t == "asks") {
    std::vector<Ask> asks;
    for (JsonObject a : d["asks"].as<JsonArray>())
      asks.push_back({a["id"] | "", a["chat"] | "", a["title"] | "", a["text"] | "", a["answer"] | false});
    agents_.setAsks(Agent::Claude, std::move(asks));
  } else if (t == "heard") {
    agents_.heard(d["n"] | 0, d["text"] | "");
  } else if (t == "error") {
    agents_.failed(Agent::Claude, d["text"] | "Something went wrong");
  }
}

void BridgeClient::open(const std::string& chat) {
  JsonDocument d;
  d["t"] = "open";
  d["chat"] = chat;
  post(d);
}

void BridgeClient::send(const std::string& chat, const std::string& text) {
  JsonDocument d;
  d["t"] = "send";
  d["chat"] = chat;
  d["text"] = text;
  post(d);
}

void BridgeClient::answer(const std::string& ask, bool allow) {
  JsonDocument d;
  d["t"] = "answer";
  d["id"] = ask;
  d["allow"] = allow;
  post(d);
}

void BridgeClient::recordStart(int take) {
  Lock l(outMutex_);
  audio_.clear();
  recording_ = true;
  ended_ = false;
  take_ = take;
  out_.push_back("{\"t\":\"rec\"}");
}

void BridgeClient::recordAudio(const int16_t* s, size_t n) {
  Lock l(outMutex_);
  if (recording_ && !ended_ && audio_.size() + n * 2 < kMaxAudio) audio_.append((const char*)s, n * 2);
}

void BridgeClient::recordEnd() {
  Lock l(outMutex_);
  ended_ = true;
}

void BridgeClient::recordCancel() {
  Lock l(outMutex_);
  audio_.clear();
  recording_ = false;
  out_.push_back("{\"t\":\"rec_cancel\"}");
}
