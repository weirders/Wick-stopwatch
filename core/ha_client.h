// Home Assistant over its WebSocket API: live states and service calls.
#pragma once
#include <ArduinoJson.h>

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>
#include <string>

#include "config.h"
#include "model.h"
#include "ws.h"

class HaClient {
 public:
  HaClient(Model& m, const Config& c) : m_(m), cfg_(c) {}

  void run(std::function<bool()> networkReady);  // never returns; give it its own task
  void stop() { stop_ = true; }

  // Safe to call from any task.
  void callService(const std::string& domain, const std::string& service, const std::string& entity,
                   const std::string& dataJson = "{}");

  void refreshCalendar() { calendarWanted_ = true; }  // now, unless that was just done

 private:
  bool session();
  void askCalendars();
  void fetchCalendar();
  void readCalendar(JsonObject response);
  void askWeather();
  void fetchWeather();
  void readWeather(JsonArray hours);
  void handle(const std::string& text);
  void handleEntities(JsonObject event);
  void applyState(const std::string& id, JsonObject diff, JsonArray removed);
  int send(JsonDocument& d);
  void later(std::function<void()> fn);

  Model& m_;
  const Config& cfg_;
  WebSocket ws_;
  std::atomic<bool> stop_{false};
  int nextId_ = 1, templateId_ = 0, entitiesId_ = 0, userId_ = 0;
  int calendarsId_ = 0, calendarId_ = 0, calendarDays_ = 14;
  uint32_t calendarAt_ = 0;
  bool calendarStale_ = false;
  int weatherEntityId_ = 0, weatherId_ = 0;  // of the two questions
  std::string weatherEntity_;                // empty: none that knows the coming hours
  uint32_t weatherAt_ = 0;
  std::vector<std::pair<std::string, std::string>> calendars_;  // entity and name
  std::atomic<bool> calendarWanted_{false};
  bool authOk_ = false;

  std::mutex queueMutex_;
  std::deque<std::function<void()>> queue_;
};
