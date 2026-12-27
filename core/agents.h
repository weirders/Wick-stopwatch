// The AI agents as the user sees them: one row of chats, and dictating to the open one.
// Behind it are the links: Hermes directly (hermes_client), Claude Code through the user's PC (bridge_client).
// Nothing here touches Home Assistant.
#pragma once
#include <string>
#include <vector>

#include "model.h"

enum class Agent { Hermes, Claude };

// What a link has to do. All of these only put work in a queue: they are called from the UI, some with the model locked.
class AgentLink {
 public:
  virtual ~AgentLink() = default;
  virtual void open(const std::string& chat) = 0;  // this chat is on the screen now, so send its lines
  virtual void send(const std::string& chat, const std::string& text) = 0;
  virtual void answer(const std::string& ask, bool allow) = 0;
  virtual void recordStart(int take) = 0;
  virtual void recordAudio(const int16_t* samples, size_t count) = 0;  // 16 kHz mono
  virtual void recordEnd() = 0;      // the text comes back with heard()
  virtual void recordCancel() = 0;
};

class AgentHub {
 public:
  explicit AgentHub(Model& m) : m_(m) {}
  void add(Agent a, AgentLink& link);  // before anything else runs

  // For the UI. Not while holding the model's lock.
  void selectChat(int step);
  void startListening();
  void pushAudio(const int16_t* samples, size_t count);
  void stopListening();
  void sendHeard();   // the user agrees with the text
  void say(const std::string& text);  // typed, in the open chat
  void cancelTalk();
  void answer(const std::string& ask, bool allow);

  // For the links.
  void lost(Agent a, bool denied, const std::string& why);  // why: for the user, can be empty
  // The agent is online with these chats. When a new chat got its real id, was and now say so.
  void setChats(Agent a, std::vector<Chat> chats, const std::string& was = "", const std::string& now = "");
  void setLines(const std::string& chat, std::vector<ChatLine> lines);  // ignored when another chat is open
  void setAsks(Agent a, std::vector<Ask> asks);
  void heard(int take, const std::string& text);
  void failed(Agent a, const std::string& message);  // shown to the user, and ends the wait for the speech recognition
  void checkReading(Agent a, uint32_t limitMs);      // call now and then: gives up when the text does not come

 private:
  static constexpr int kCount = 2;
  AgentLink* selected();  // model lock held, and so for the next ones
  LinkState& state(Agent a) { return a == Agent::Hermes ? m_.hermes : m_.claude; }
  void rebuild();
  void openChat();

  Model& m_;
  // The rest is guarded by the model's lock.
  AgentLink* links_[kCount] = {};
  std::vector<Chat> chats_[kCount];
  std::vector<Ask> asks_[kCount];
  std::string openId_;
  AgentLink* recorder_ = nullptr;  // who gets the sound
  bool picked_ = false;            // the user chose the open chat
  int take_ = 0;                   // number of the newest recording, older texts are dropped
  uint32_t readAt_ = 0;
};
