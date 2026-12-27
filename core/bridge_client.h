// Claude Code. Talks to bridge/bridge.py on the user's computer, which knows the running sessions there
// and turns speech into text.
#pragma once
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <ArduinoJson.h>

#include "agents.h"
#include "config.h"
#include "ws.h"

class BridgeClient : public AgentLink {
 public:
  BridgeClient(AgentHub& a, const Config& c) : agents_(a), cfg_(c) {}

  void run(std::function<bool()> networkReady);  // give it its own task

  void open(const std::string& chat) override;
  void send(const std::string& chat, const std::string& text) override;
  void answer(const std::string& ask, bool allow) override;
  void recordStart(int take) override;
  void recordAudio(const int16_t* samples, size_t count) override;
  void recordEnd() override;
  void recordCancel() override;

 private:
  bool session();  // true when the bridge let us in
  void handle(const std::string& text);
  void post(JsonDocument& d);

  AgentHub& agents_;
  const Config& cfg_;
  WebSocket ws_;
  bool online_ = false, denied_ = false;

  std::mutex outMutex_;  // for the rest
  std::vector<std::string> out_;
  std::string audio_;
  bool recording_ = false, ended_ = false;
  int take_ = 0;
};
