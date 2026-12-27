#include "hermes_client.h"

#include <string.h>

#include <algorithm>
#include <random>

#include "http.h"
#include "platform.h"

static constexpr int kChats = 6, kLines = 14;
static constexpr size_t kMaxText = 1500, kMaxTitle = 40, kMaxAsk = 500;
static constexpr size_t kBlock = 32000, kMaxSound = 16000 * 2 * 60;
static constexpr uint32_t kRefreshMs = 20000, kAnswerMs = 30000, kReadLimitMs = 75000;
static const char* kNew = "hnew";  // the entry that starts a new chat

using Lock = std::lock_guard<std::mutex>;

static std::string clip(const std::string& s, size_t max) {
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  if (a == std::string::npos) return "";
  std::string t = s.substr(a, b - a + 1);
  if (t.size() <= max) return t;
  while (max && ((unsigned char)t[max] & 0xC0) == 0x80) max--;  // not in the middle of a letter
  return t.substr(0, max) + "…";
}

// A message that was sent while Hermes was busy is stored together with a note for the model about where it came from.
static std::string withoutNotes(std::string s) {
  const char *start = "Gateway message origin (", *end = "fields are insufficient.\n\n";
  for (size_t a; (a = s.find(start)) != std::string::npos;) {
    size_t b = s.find(end, a);
    if (b == std::string::npos) break;
    s.erase(a, b + strlen(end) - a);
  }
  return s;
}

static std::string uuid() {
  static std::random_device rnd;
  uint32_t r[4] = {rnd(), rnd(), rnd(), rnd()};
  char b[40];
  snprintf(b, sizeof b, "%08x-%04x-4%03x-%04x-%04x%08x", (unsigned)r[0], (unsigned)(r[1] >> 16), (unsigned)(r[1] & 0xFFF),
           (unsigned)(0x8000 | (r[2] >> 18)), (unsigned)(r[2] & 0xFFFF), (unsigned)r[3]);
  return b;
}

// ---- The connection

void HermesClient::run(std::function<bool()> networkReady) {
  int backoff = 1000, refusals = 0;
  for (;;) {
    if (!networkReady()) {
      plat::sleepMs(200);
      continue;
    }
    bool wasOnline = session();
    // While Hermes is starting it refuses everyone for a moment, so once says nothing about the token.
    refusals = ws_.status() == 401 || ws_.status() == 403 ? refusals + 1 : 0;
    bool denied = refusals > 1;
    ws_.close();
    agents_.lost(Agent::Hermes, denied, ws_.why());
    {
      Lock l(mutex_);
      jobs_.clear();  // a message or a permission must never go out minutes later
    }
    auto calls = std::move(calls_);
    calls_.clear();
    for (auto& [id, c] : calls) c.done(JsonObject(), "the connection was lost");
    sessions_.clear();
    shown_.clear();
    questions_.clear();
    open_.clear();
    backoff = denied ? 20000 : refusals ? 5000 : wasOnline ? 1000 : std::min(backoff * 2, 20000);
    plat::sleepMs(backoff);
  }
}

bool HermesClient::session() {
  online_ = false;
  if (!ws_.connect(cfg_.hermes, "/api/ws?token=" + cfg_.hermesToken, 10000)) {
    plat::log("hermes: cannot connect to %s, status %d", cfg_.hermes.hostHeader().c_str(), ws_.status());
    return false;
  }
  uint32_t refreshed = plat::ms();
  refresh();
  std::string text;
  while (ws_.isOpen()) {
    auto r = ws_.poll(text, 40);
    if (r == WebSocket::Closed) break;
    if (r == WebSocket::Text) handle(text);
    if (r == WebSocket::TooBig) {
      auto it = std::find_if(calls_.begin(), calls_.end(), [](auto& c) { return c.second.big; });
      if (it != calls_.end()) {
        Done done = std::move(it->second.done);
        calls_.erase(it);
        done(JsonObject(), "too big");
      }
    }
    uint32_t now = plat::ms();
    // Every refresh gets an answer, so silence means that the connection is gone.
    if (std::any_of(calls_.begin(), calls_.end(), [&](auto& c) { return now - c.second.at > kAnswerMs; })) break;
    if (now - refreshed > kRefreshMs) {
      refreshed = now;
      refresh();
    }
    agents_.checkReading(Agent::Hermes, kReadLimitMs);
    std::vector<Job> due;
    {
      Lock l(mutex_);
      for (size_t i = 0; i < jobs_.size();) {
        if ((int32_t)(now - jobs_[i].due) < 0) {
          i++;
        } else {
          due.push_back(std::move(jobs_[i]));
          jobs_.erase(jobs_.begin() + i);
        }
      }
    }
    for (Job& j : due) j.fn();
  }
  return online_;
}

void HermesClient::later(int ms, std::function<void()> fn) {
  Lock l(mutex_);
  jobs_.push_back({plat::ms() + ms, std::move(fn)});
}

void HermesClient::call(const char* method, Fill fill, Done done, bool big) {
  JsonDocument d;
  d["jsonrpc"] = "2.0";
  d["id"] = ++count_;
  d["method"] = method;
  fill(d["params"].to<JsonObject>());
  std::string s;
  serializeJson(d, s);
  calls_[count_] = {plat::ms(), big, std::move(done)};
  ws_.sendText(s);
}

void HermesClient::handle(const std::string& text) {
  // Leaves out what the watch does not use, such as the output of tools and the thoughts of the model.
  static const JsonDocument filter = [] {
    JsonDocument f;
    f["id"] = f["method"] = f["params"] = true;
    f["error"]["message"] = true;
    JsonObject r = f["result"].to<JsonObject>();
    for (const char* k : {"session_id", "execution_generation", "running", "prompts"}) r[k] = true;
    for (const char* k : {"id", "source", "title", "preview", "message_count", "last_active_at", "started_at"}) r["sessions"][0][k] = true;
    for (const char* k : {"row_id", "row_kind", "role", "text"}) r["rows"][0][k] = true;
    return f;
  }();
  JsonDocument d;
  auto err = deserializeJson(d, text, DeserializationOption::Filter(filter), DeserializationOption::NestingLimit(40));
  if (err) {
    plat::log("hermes: could not read a message of %u bytes: %s", (unsigned)text.size(), err.c_str());
    return;
  }
  if (d["method"].is<const char*>()) {
    if (d["method"] == "event") event(d["params"]);
    return;
  }
  auto it = calls_.find(d["id"] | 0);
  if (it == calls_.end()) return;
  Done done = std::move(it->second.done);
  calls_.erase(it);
  std::string error;
  if (!d["error"].isNull()) {
    error = d["error"]["message"] | "unknown error";
    std::replace(error.begin(), error.end(), '_', ' ');
  }
  done(d["result"], error);
}

// ---- The list of chats

void HermesClient::refresh() {
  if (!found_.empty()) return;  // still busy with the last one
  list("stored");
}

// Neither list has every chat: "stored" leaves out open ones, "live" leaves out those from before a restart.
void HermesClient::list(const char* scope) {
  bool last = !strcmp(scope, "live");
  call("session.list", [=](JsonObject p) {
    p["scope"] = scope;
    p["picker"] = true;
    p["limit"] = 30;
  }, [=, this](JsonObject r, const std::string& error) {
    if (!error.empty()) {
      plat::log("hermes: list: %s", error.c_str());
      found_.clear();
      return;
    }
    for (JsonObject s : r["sessions"].as<JsonArray>()) {
      std::string id = s["id"] | "", source = s["source"] | "";
      if (id.empty() || source == "cron" || source == "tool" || source == "subagent" || (s["message_count"] | 1) == 0) continue;
      Session& f = found_[id];
      std::string title = s["title"] | "";
      f.title = clip(!title.empty() ? title : std::string(s["preview"] | ""), kMaxTitle);
      f.active = s["last_active_at"] | s["started_at"] | 0.0;
    }
    if (!last) return list("live");
    online_ = true;
    for (auto& [id, f] : found_) {
      Session& s = sessions_[id];
      s.title = f.title;
      bool news = s.active && f.active > s.active;
      s.active = f.active;
      if (news && id == open_ && !s.busy) load(id);  // normally the events were first
    }
    std::vector<std::string> ids;
    for (auto& [id, s] : sessions_)
      if (found_.count(id) || s.busy) ids.push_back(id);
    found_.clear();
    std::sort(ids.begin(), ids.end(), [this](auto& a, auto& b) { return sessions_[a].active > sessions_[b].active; });
    // A chat that waits for its answer stays, even when others are newer. So does the one on the screen: otherwise the
    // watch would jump to another chat, and the next words would go there.
    std::vector<std::string> top;
    for (auto& id : ids)
      if ((int)top.size() < kChats || sessions_[id].busy || id == open_) top.push_back(id);
    shown_ = top;
    for (auto it = sessions_.begin(); it != sessions_.end();) {
      if (std::find(top.begin(), top.end(), it->first) != top.end()) {
        ++it;
        continue;
      }
      if (it->second.joined)
        call("session.detach", [&](JsonObject p) { p["session_id"] = it->first; }, [](JsonObject, const std::string&) {});
      it = sessions_.erase(it);
    }
    show();
    bool unknown = false;
    for (auto& id : top) {
      if (!sessions_[id].joined) join(id);
      unknown |= asked_.insert(id).second;
    }
    if (unknown) {
      Lock l(mutex_);
      wantNames_ = true;
    }
  });
}

void HermesClient::show(const std::string& was, const std::string& now) {
  std::vector<Chat> chats;
  for (auto& id : shown_) {
    auto& s = sessions_[id];
    auto name = names_.find(id);
    chats.push_back({"h" + id, "Hermes", name != names_.end() ? name->second : s.title.empty() ? "Untitled" : s.title, s.busy});
  }
  chats.push_back({kNew, "Hermes", "New chat"});
  agents_.setChats(Agent::Hermes, std::move(chats), was, now);
}

// From then on Hermes tells what happens in this chat, also what is written in Telegram.
void HermesClient::join(const std::string& id) {
  sessions_[id].joined = true;
  call("session.resume", [&](JsonObject p) {
    p["session_id"] = id;
    p["omit_messages"] = true;
  }, [=, this](JsonObject r, const std::string& error) {
    auto it = sessions_.find(id);
    if (it == sessions_.end()) return;
    if (!error.empty()) return plat::log("hermes: join: %s", error.c_str());  // it can still be read
    it->second.generation = r["execution_generation"] | (int64_t)0;
    it->second.busy = r["running"] | false;
    for (JsonObject p : r["prompts"].as<JsonArray>()) question(id, p, p["kind"] == "approval");
    show();
  });
}

// ---- One chat

void HermesClient::showLines(const std::string& id) {
  if (id != open_) return;
  std::vector<ChatLine> lines;
  for (Line& l : sessions_[id].lines) lines.push_back({l.me, clip(l.text, kMaxText)});
  drawnAt_ = plat::ms();
  agents_.setLines("h" + id, std::move(lines));
}

void HermesClient::load(const std::string& id, bool evenBusy, int limit) {
  auto it = sessions_.find(id);
  if (it == sessions_.end() || (it->second.busy && !evenBusy)) return;
  call("session.transcript", [&](JsonObject p) {
    p["session_id"] = id;
    p["limit"] = limit;
    p["order"] = "latest";
  }, [=, this](JsonObject r, const std::string& error) {
    auto it = sessions_.find(id);
    if (it == sessions_.end()) return;
    if (error == "too big" && limit > 2) return load(id, evenBusy, limit / 3);
    if (!error.empty()) return plat::log("hermes: transcript: %s", error.c_str());
    Session& s = it->second;
    std::vector<Line> lines, unsaved;
    int64_t last = 0;
    for (Line& l : s.lines)
      if (!l.key.empty() && s.busy) unsaved.push_back(l);
    for (JsonObject x : r["rows"].as<JsonArray>()) {
      std::string role = x["role"] | "";
      bool me = role == "user";
      std::string text = clip(me ? withoutNotes(x["text"] | "") : std::string(x["text"] | ""), kMaxText);
      if (x["row_kind"] != "message" || (!me && role != "assistant") || text.empty()) continue;
      last = x["row_id"] | (int64_t)0;
      if (last > s.stored)  // this one was still in our own list
        unsaved.erase(std::remove_if(unsaved.begin(), unsaved.end(), [&](Line& l) { return l.me == me && l.text == text; }), unsaved.end());
      lines.push_back({me, text, ""});
    }
    if (!s.busy) s.stored = last;
    lines.insert(lines.end(), unsaved.begin(), unsaved.end());
    if (lines.size() > kLines) lines.erase(lines.begin(), lines.end() - kLines);
    s.lines = std::move(lines);
    showLines(id);
  }, true);
}

void HermesClient::submit(const std::string& id, const std::string& text) {
  Session& s = sessions_[id];
  std::string key = uuid();
  s.lines.push_back({true, clip(text, kMaxText), key});
  s.busy = true;
  show();
  showLines(id);
  call("prompt.submit", [&](JsonObject p) {
    p["session_id"] = id;
    p["text"] = text;
    p["submission_id"] = key;
  }, [=, this](JsonObject, const std::string& error) {
    if (error.empty()) return;
    agents_.failed(Agent::Hermes, clip("Not sent: " + error, 120));
    auto it = sessions_.find(id);
    if (it == sessions_.end() || !ws_.isOpen()) return;
    it->second.busy = false;
    show();
    load(id);
  });
}

void HermesClient::open(const std::string& chat) {
  later(0, [=, this] {
    open_ = chat == kNew ? "" : chat.substr(1);
    if (open_.empty()) return;
    showLines(open_);
    load(open_, true);
  });
}

void HermesClient::send(const std::string& chat, const std::string& text) {
  later(0, [=, this] {
    if (chat != kNew) return submit(chat.substr(1), text);
    call("session.create", [](JsonObject p) { p["source"] = "tui"; }, [=, this](JsonObject r, const std::string& error) {
      std::string id = r["session_id"] | "";
      if (id.empty()) {
        agents_.failed(Agent::Hermes, clip("No new chat: " + error, 120));
        if (ws_.isOpen()) show();
        return;
      }
      Session& s = sessions_[id];
      s.title = clip(text, kMaxTitle);
      s.busy = true;
      s.active = shown_.empty() ? 1 : sessions_[shown_[0]].active + 1;  // until the list has the real time
      shown_.insert(shown_.begin(), id);
      asked_.insert(id);
      open_ = id;
      show(kNew, "h" + id);
      join(id);
      submit(id, text);
    });
  });
}

void HermesClient::event(JsonObject e) {
  std::string type = e["type"] | "", id = e["session_id"] | "";
  auto it = sessions_.find(id);
  if (it == sessions_.end()) return;
  Session& s = it->second;
  JsonObject p = e["payload"];
  if (e["execution_generation"].is<int64_t>()) s.generation = e["execution_generation"];
  if (type == "message.start") {
    s.busy = true;
    show();
    later(1000, [=, this] { load(id, true); });  // shows the question when that was typed in Telegram
  } else if (type == "message.delta") {
    // A new segment is a new message, such as after running a command.
    std::string key = "a" + p["turn_id"].as<std::string>() + "-" + p["segment"].as<std::string>();
    auto line = std::find_if(s.lines.begin(), s.lines.end(), [&](Line& l) { return l.key == key; });
    if (line == s.lines.end()) {
      s.lines.push_back({false, "", key});
      line = s.lines.end() - 1;
    }
    if (line->text.size() < kMaxText) line->text += p["text"] | "";
    if (s.lines.size() > kLines + 2) s.lines.erase(s.lines.begin());
    if (plat::ms() - drawnAt_ > 300) showLines(id);
  } else if (type == "message.complete") {
    s.busy = false;
    dropQuestions([&](const Question& q) { return q.session == id; });
    if (id == open_ && (p["outcome"] == "failed" || p["status"] == "error")) agents_.failed(Agent::Hermes, "Hermes could not finish");
    showLines(id);
    show();
    load(id);
  } else if (type == "approval.request" || type == "clarify.request") {
    question(id, p, type[0] == 'a');
  } else if (type == "approval.settled" || type == "clarify.settled" || type == "approval.cancelled") {  // perhaps in Telegram
    std::string prompt = p["prompt_id"] | "";
    dropQuestions([&](const Question& q) { return q.session == id && (prompt.empty() || prompt == q.prompt); });
  }
}

// ---- Questions

void HermesClient::question(const std::string& id, JsonObject p, bool approval) {
  std::string prompt = p["prompt_id"] | "", text;
  bool can = false;
  if (approval) {
    for (const char* k : {"description", "command", "path", "host"})
      if (p[k].is<const char*>() && p[k].as<std::string>() != "") text += (text.empty() ? "" : "\n") + p[k].as<std::string>();
    for (JsonVariant c : p["choices"].as<JsonArray>()) can |= c == "once";
    if (p["jobs"].size()) can = false;  // more than one thing at a time
  } else {
    text = p["question"] | "";
    for (JsonVariant c : p["choices"].as<JsonArray>()) text += "\n• " + c.as<std::string>();
  }
  dropQuestions([&](const Question& q) { return q.session == id && q.prompt == prompt; });
  questions_.push_back({id, prompt, p["execution_generation"] | (int64_t)0,
                        {"h" + id + "/" + prompt, "h" + id, "Hermes asks", clip(text, kMaxAsk), can}});
  showQuestions();
}

void HermesClient::showQuestions() {
  std::vector<Ask> asks;
  for (Question& q : questions_) asks.push_back(q.ask);
  agents_.setAsks(Agent::Hermes, std::move(asks));
}

void HermesClient::dropQuestions(const std::function<bool(const Question&)>& test) {
  size_t n = questions_.size();
  questions_.erase(std::remove_if(questions_.begin(), questions_.end(), test), questions_.end());
  if (questions_.size() != n) showQuestions();
}

void HermesClient::answer(const std::string& ask, bool allow) {
  later(0, [=, this] {
    auto it = std::find_if(questions_.begin(), questions_.end(), [&](Question& q) { return q.ask.id == ask; });
    if (it == questions_.end()) return;
    Question q = *it;
    questions_.erase(it);
    call("approval.respond", [&](JsonObject p) {
      p["session_id"] = q.session;
      p["prompt_id"] = q.prompt;
      p["choice"] = allow ? "once" : "deny";
      p["execution_generation"] = q.generation ? q.generation : sessions_[q.session].generation;
    }, [=, this](JsonObject, const std::string& error) {
      if (!error.empty()) agents_.failed(Agent::Hermes, clip("Not answered: " + error, 120));
    });
  });
}

// ---- Speech, and the names of groups. A task of its own, because these can take a while.

void HermesClient::recordStart(int take) {
  Lock l(mutex_);
  sound_.clear();
  soundSize_ = 0;
  recording_ = true;
  ended_ = false;
  take_ = take;
}

void HermesClient::recordAudio(const int16_t* samples, size_t count) {
  Lock l(mutex_);
  size_t n = count * 2;
  if (!recording_ || ended_ || soundSize_ + n > kMaxSound) return;
  if (sound_.empty() || sound_.back().size() + n > kBlock) {
    sound_.emplace_back();
    sound_.back().reserve(kBlock);
  }
  sound_.back().append((const char*)samples, n);
  soundSize_ += n;
}

void HermesClient::recordEnd() {
  Lock l(mutex_);
  ended_ = true;
}

void HermesClient::recordCancel() {
  Lock l(mutex_);
  recording_ = false;
  sound_.clear();
}

void HermesClient::runHttp() {
  for (;;) {
    Sound sound;
    int take = 0;
    bool names = false;
    {
      Lock l(mutex_);
      if (recording_ && ended_) {
        sound.swap(sound_);
        take = take_;
        recording_ = false;
      } else if (wantNames_ && !recording_) {
        wantNames_ = false;
        names = true;
      }
    }
    if (take) transcribe(sound, take);
    else if (names) readNames();
    else plat::sleepMs(30);
  }
}

namespace {
// Sends base64 text in pieces, so that a long recording is not in memory twice.
class Base64Writer {
 public:
  explicit Base64Writer(Link& l) : link_(l) {}
  void add(const char* d, size_t n) {
    for (size_t i = 0; i < n; i++) {
      have_ = have_ << 8 | (uint8_t)d[i];
      if (++count_ == 3) put(4);
    }
  }
  bool finish() {
    if (count_) {
      int letters = count_ + 1;
      have_ <<= 8 * (3 - count_);
      put(letters);
      out_.append(4 - letters, '=');
    }
    return ok_ && link_.write(out_.data(), out_.size());
  }

 private:
  void put(int letters) {
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < letters; i++) out_ += abc[have_ >> (18 - 6 * i) & 63];
    have_ = count_ = 0;
    if (out_.size() < 4096) return;
    ok_ = ok_ && link_.write(out_.data(), out_.size());
    out_.clear();
  }
  Link& link_;
  std::string out_;
  uint32_t have_ = 0;
  int count_ = 0;
  bool ok_ = true;
};
}  // namespace

std::shared_ptr<const Sound> HermesClient::lastSound() {
  Lock l(mutex_);
  return last_;
}

void HermesClient::transcribe(Sound& sound, int take) {
  uint32_t size = 0;
  for (auto& s : sound) size += s.size();
  if (size < 16000 * 2 * 6 / 10) return agents_.heard(take, "");  // too short to hold a word
  SoundLevel level = evenOut(sound);
  plat::log("hermes: recorded %u ms, peak %d%%, cut off %d samples, made %.1fx louder", (unsigned)(size / 32), level.peak * 100 / 32768,
            level.cut, level.gain);
  std::string wav = "RIFF....WAVEfmt ";
  auto num = [&](uint32_t v, int bytes) {
    for (int i = 0; i < bytes; i++) wav += (char)(v >> (8 * i));
  };
  num(16, 4), num(1, 2), num(1, 2), num(16000, 4), num(32000, 4), num(2, 2), num(16, 2);  // 16 kHz, one channel, 16 bits
  wav += "data";
  num(size, 4);
  for (int i = 0; i < 4; i++) wav[4 + i] = (char)((size + 36) >> (8 * i));

  const std::string before = "{\"data_url\":\"data:audio/wav;base64,", after = "\"}";
  size_t length = before.size() + (wav.size() + size + 2) / 3 * 4 + after.size();
  std::string answer;
  uint32_t start = plat::ms();
  int status = httpRequest(cfg_.hermes, "POST", "/api/audio/transcribe",
                           "X-Hermes-Session-Token: " + cfg_.hermesToken + "\r\nContent-Type: application/json\r\n", length, [&](Link& l) {
    if (!l.write(before.data(), before.size())) return false;
    Base64Writer w(l);
    w.add(wav.data(), wav.size());
    for (auto& s : sound) w.add(s.data(), s.size());
    return w.finish() && l.write(after.data(), after.size());
  }, answer, kReadLimitMs - 10000);
  plat::log("hermes: speech of %u ms took %u ms, status %d", (unsigned)(size / 32), (unsigned)(plat::ms() - start), status);
  {
    auto keep = std::make_shared<const Sound>(std::move(sound));
    Lock l(mutex_);
    last_ = std::move(keep);
  }
  JsonDocument d;
  bool json = !deserializeJson(d, answer);
  if (status == 200 && json) return agents_.heard(take, clip(d["transcript"] | "", 4000));
  std::string why = json ? d["detail"] | "" : "";
  agents_.failed(Agent::Hermes, why.empty() ? "Hermes could not turn it into text" : clip("Speech: " + why, 120));
}

void HermesClient::readNames() {
  std::string answer;
  int status = httpRequest(cfg_.hermes, "GET", "/api/sessions?limit=40", "X-Hermes-Session-Token: " + cfg_.hermesToken + "\r\n", 0, nullptr,
                           answer, 15000);
  JsonDocument filter;
  for (const char* k : {"id", "chat_type", "display_name"}) filter["sessions"][0][k] = true;
  auto d = std::make_shared<JsonDocument>();
  if (status != 200 || deserializeJson(*d, answer, DeserializationOption::Filter(filter), DeserializationOption::NestingLimit(40)))
    return plat::log("hermes: no names of groups, status %d", status);  // chats then show their title
  later(0, [=, this] {
    for (JsonObject s : (*d)["sessions"].as<JsonArray>()) {
      std::string type = s["chat_type"] | "dm", name = clip(s["display_name"] | "", kMaxTitle);
      if (type != "dm" && !name.empty()) names_[s["id"] | ""] = name;
    }
    if (online_) show();
  });
}
