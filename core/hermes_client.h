// Hermes Agent, through its own Webapp connection. Nothing of ours runs on the server.
//   /api/ws                 the same messages its own apps use: chats, answers, permissions
//   /api/audio/transcribe   speech to text
//   /api/sessions           only for the names of Telegram groups
// Written against Hermes Agent 1.1.0.
#pragma once
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <ArduinoJson.h>

#include "agents.h"
#include "config.h"
#include "sound.h"
#include "ws.h"

class HermesClient : public AgentLink {
 public:
  HermesClient(AgentHub& a, const Config& c) : agents_(a), cfg_(c) {}

  void run(std::function<bool()> networkReady);  // give each its own task
  void runHttp();

  void open(const std::string& chat) override;
  void send(const std::string& chat, const std::string& text) override;
  void answer(const std::string& ask, bool allow) override;
  void recordStart(int take) override;
  void recordAudio(const int16_t* samples, size_t count) override;
  void recordEnd() override;
  void recordCancel() override;
  std::shared_ptr<const Sound> lastSound();  // what was sent to Hermes the last time, to listen back to

 private:
  struct Line {
    bool me;
    std::string text;
    std::string key;  // empty: stored by Hermes. Otherwise it was just sent, or is being written
  };
  struct Session {
    std::string title;
    double active = 0;       // time of the last message
    bool busy = false, joined = false;
    int64_t generation = 0;  // Hermes wants it back with an answer to a permission question
    int64_t stored = 0;      // the last message that was stored when Hermes was not busy
    std::vector<Line> lines;
  };
  struct Question {
    std::string session, prompt;
    int64_t generation;
    Ask ask;
  };
  using Fill = std::function<void(JsonObject)>;
  using Done = std::function<void(JsonObject result, const std::string& error)>;  // error is empty when it worked
  struct Call {
    uint32_t at;
    bool big;  // the answer can be too big for the watch
    Done done;
  };

  bool session();  // true when Hermes let us in
  void call(const char* method, Fill params, Done done, bool big = false);
  void handle(const std::string& text);
  void event(JsonObject e);
  void refresh();
  void list(const char* scope);
  void show(const std::string& was = "", const std::string& now = "");
  void showLines(const std::string& id);
  void join(const std::string& id);
  void load(const std::string& id, bool evenBusy = false, int limit = 24);
  void submit(const std::string& id, const std::string& text);
  void question(const std::string& id, JsonObject p, bool approval);
  void dropQuestions(const std::function<bool(const Question&)>& test);
  void showQuestions();
  void later(int ms, std::function<void()> fn);  // runs in the task of the connection. The only door for other tasks
  void transcribe(Sound& sound, int take);
  void readNames();

  AgentHub& agents_;
  const Config& cfg_;

  // Only for the task of the connection.
  WebSocket ws_;
  bool online_ = false;
  int count_ = 0;
  std::map<int, Call> calls_;
  std::map<std::string, Session> sessions_;  // all that were listed or are in use
  std::map<std::string, Session> found_;     // while a new list comes in
  std::vector<std::string> shown_;           // the ones on the watch, newest first
  std::vector<Question> questions_;
  std::map<std::string, std::string> names_;  // of Telegram groups
  std::set<std::string> asked_;               // sessions whose name was looked up
  std::string open_;
  uint32_t drawnAt_ = 0;

  std::mutex mutex_;  // for the rest
  struct Job {
    uint32_t due;
    std::function<void()> fn;
  };
  std::vector<Job> jobs_;
  bool wantNames_ = false;
  Sound sound_;
  std::shared_ptr<const Sound> last_;
  size_t soundSize_ = 0;
  bool recording_ = false, ended_ = false;
  int take_ = 0;
};
