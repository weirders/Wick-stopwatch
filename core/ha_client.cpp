#include "ha_client.h"

#include <math.h>
#include <string.h>
#include <time.h>

#include "platform.h"

static constexpr uint32_t kPingEveryMs = 25000, kSilenceLimitMs = 40000;
static constexpr uint32_t kCalendarEveryMs = 10 * 60000, kCalendarSoonestMs = 30000;
static constexpr uint32_t kWeatherEveryMs = 20 * 60000;
static constexpr size_t kWeatherHours = 24;
static constexpr size_t kMaxAppointments = 150;

using Lock = std::lock_guard<std::mutex>;

int HaClient::send(JsonDocument& d) {
  int id = nextId_++;
  d["id"] = id;
  std::string s;
  serializeJson(d, s);
  ws_.sendText(s);
  return id;
}

void HaClient::later(std::function<void()> fn) {
  Lock l(queueMutex_);
  if (queue_.size() < 32) queue_.push_back(std::move(fn));
}

void HaClient::run(std::function<bool()> networkReady) {
  if (!cfg_.hasHa()) {
    Lock l(m_.mutex);
    m_.ha = HaState::NotSetUp;
    m_.changed();
    return;
  }
  int backoff = 1000;
  while (!stop_) {
    if (!networkReady()) {
      plat::sleepMs(200);
      continue;
    }
    {
      Lock l(m_.mutex);
      if (m_.ha != HaState::BadToken) m_.ha = HaState::Connecting;
      m_.changed();
    }
    bool wasOnline = session();
    ws_.close();
    bool badToken;
    {
      Lock l(m_.mutex);
      badToken = m_.ha == HaState::BadToken;
      if (!badToken) m_.ha = HaState::Offline;
      m_.haWhy = ws_.why();
      m_.changed();
    }
    {
      // Never replay old taps after a reconnect: a light should not switch minutes later.
      Lock l(queueMutex_);
      queue_.clear();
    }
    backoff = badToken ? 60000 : wasOnline ? 1000 : std::min(backoff * 2, 30000);
    for (int t = 0; t < backoff && !stop_; t += 200) plat::sleepMs(200);
  }
}

bool HaClient::session() {
  authOk_ = false;
  nextId_ = 1;
  templateId_ = entitiesId_ = userId_ = calendarsId_ = calendarId_ = weatherEntityId_ = weatherId_ = 0;
  weatherEntity_.clear();
  calendarStale_ = false;
  if (!ws_.connect({cfg_.haHost, cfg_.haPort}, "/api/websocket", 10000)) {
    plat::log("ha: cannot reach %s:%d", cfg_.haHost.c_str(), cfg_.haPort);
    return false;
  }
  uint32_t lastRx = plat::ms(), lastPing = lastRx;
  std::string text;
  while (!stop_) {
    auto r = ws_.poll(text, 40);
    if (r == WebSocket::Closed) break;
    uint32_t now = plat::ms();
    if (r == WebSocket::Text) {
      lastRx = now;
      handle(text);
    }
    if (r == WebSocket::TooBig && calendarId_ && calendarDays_ > 2) {  // long descriptions, so ask for fewer days
      calendarDays_ = 2;
      calendarStale_ = true;
    }
    if (now - lastRx > kSilenceLimitMs) break;
    if (!authOk_) continue;
    if (now - lastPing > kPingEveryMs) {
      lastPing = now;
      JsonDocument d;
      d["type"] = "ping";
      send(d);
    }
    if (calendarWanted_.exchange(false) && now - calendarAt_ > kCalendarSoonestMs) calendarStale_ = true;
    if (calendarStale_ || (!calendars_.empty() && now - calendarAt_ > kCalendarEveryMs)) fetchCalendar();
    if (!weatherEntity_.empty() && now - weatherAt_ > kWeatherEveryMs) fetchWeather();
    for (;;) {
      std::function<void()> fn;
      {
        Lock l(queueMutex_);
        if (queue_.empty()) break;
        fn = std::move(queue_.front());
        queue_.pop_front();
      }
      fn();
    }
  }
  return authOk_;
}

void HaClient::handle(const std::string& text) {
  JsonDocument d;
  if (deserializeJson(d, text)) {
    plat::log("ha: could not read a message of %u bytes", (unsigned)text.size());
    return;
  }
  const char* type = d["type"] | "";
  int id = d["id"] | 0;
  if (!strcmp(type, "auth_required")) {
    JsonDocument a;
    a["type"] = "auth";
    a["access_token"] = cfg_.haToken;
    std::string s;
    serializeJson(a, s);
    ws_.sendText(s);
  } else if (!strcmp(type, "auth_invalid")) {
    Lock l(m_.mutex);
    m_.ha = HaState::BadToken;
    m_.changed();
  } else if (!strcmp(type, "auth_ok")) {
    authOk_ = true;
    {
      Lock l(m_.mutex);
      m_.ha = HaState::Online;
      m_.haWhy.clear();
      m_.changed();
    }
    // One template gives the labelled entities, the people and the home position in a small answer.
    JsonDocument t;
    t["type"] = "render_template";
    t["variables"]["label"] = cfg_.haLabel;
    t["report_errors"] = true;
    t["template"] =
        "{{ {'e': label_entities(label), 'p': states.person | map(attribute='entity_id') | list,"
        " 'h': [state_attr('zone.home', 'latitude'), state_attr('zone.home', 'longitude')]} | to_json }}";
    templateId_ = send(t);
    JsonDocument u;
    u["type"] = "auth/current_user";
    userId_ = send(u);
    askCalendars();
    askWeather();
  } else if (!strcmp(type, "result")) {
    if (!(d["success"] | false)) {
      const char* msg = d["error"]["message"] | "Home Assistant refused the request";
      plat::log("ha: request %d failed: %s", id, msg);
      Lock l(m_.mutex);
      if (id == calendarId_) m_.calendarWhy = msg;
      else if (id == weatherId_ || id == weatherEntityId_) m_.weather.clear();  // not worth a message
      else m_.toast = msg;
      m_.changed();
    } else if (id == calendarId_) {
      readCalendar(d["result"]["response"]);
    } else if (id == weatherId_) {
      readWeather(d["result"]["response"][weatherEntity_]["forecast"]);
    } else if (id == userId_) {
      Lock l(m_.mutex);
      m_.haUser = d["result"]["id"] | "";
    }
  } else if (!strcmp(type, "event")) {
    if (id == templateId_ && templateId_) {
      if (!d["event"]["error"].isNull()) {
        plat::log("ha: template error: %s", d["event"]["error"].as<std::string>().c_str());
        return;
      }
      JsonDocument parsed;
      JsonVariant r = d["event"]["result"];
      if (r.is<const char*>()) {
        deserializeJson(parsed, r.as<const char*>());
        r = parsed.as<JsonVariant>();
      }
      JsonDocument sub, unsub;
      unsub["type"] = "unsubscribe_events";
      unsub["subscription"] = templateId_;
      templateId_ = 0;
      send(unsub);
      JsonArray ids = sub["entity_ids"].to<JsonArray>();
      {
        Lock l(m_.mutex);
        m_.controls.clear();
        m_.trackers.clear();
        auto add = [&](JsonVariant v) {
          Entity e;
          e.id = v.as<std::string>();
          std::string dom = e.domain();
          if (dom == "calendar" || dom == "weather") return;  // those have a place of their own
          auto& list = dom == "person" || dom == "device_tracker" ? m_.trackers : m_.controls;
          for (auto& x : list)
            if (x.id == e.id) return;
          list.push_back(e);
          ids.add(e.id);
        };
        for (JsonVariant v : r["e"].as<JsonArray>()) add(v);
        for (JsonVariant v : r["p"].as<JsonArray>()) add(v);
        m_.hasHome = r["h"][0].is<double>() && r["h"][1].is<double>();
        m_.homeLat = r["h"][0] | 0.0;
        m_.homeLon = r["h"][1] | 0.0;
        m_.listLoaded = true;
        m_.changed();
      }
      // An empty list would subscribe to everything in the house.
      if (ids.size()) {
        sub["type"] = "subscribe_entities";
        entitiesId_ = send(sub);
      }
    } else if (id == calendarsId_ && calendarsId_) {
      JsonDocument parsed;
      JsonVariant r = d["event"]["result"];
      if (r.is<const char*>()) {
        deserializeJson(parsed, r.as<const char*>());
        r = parsed.as<JsonVariant>();
      }
      calendars_.clear();
      for (size_t i = 0; i < r["c"].size(); i++) calendars_.push_back({r["c"][i] | "", r["n"][i] | ""});
      calendarStale_ = true;
    } else if (id == weatherEntityId_ && weatherEntityId_) {
      weatherEntity_ = d["event"]["result"] | "";
      if (!weatherEntity_.empty()) fetchWeather();
    } else if (id == entitiesId_ && entitiesId_) {
      handleEntities(d["event"]);
    }
  }
}

// Home Assistant sends the answer to this again when a calendar comes, goes or has another next appointment.
void HaClient::askCalendars() {
  JsonDocument t;
  t["type"] = "render_template";
  t["variables"]["label"] = cfg_.haLabel;
  t["template"] =
      "{% set all = states.calendar | map(attribute='entity_id') | sort %}"
      "{% set mine = label_entities(label) | select('in', all) | sort %}{% set use = mine or all %}"
      "{{ {'c': use, 'n': use | map('state_attr', 'friendly_name') | list,"
      " 's': (use | map('state_attr', 'start_time') | list) + (use | map('state_attr', 'message') | list)} | to_json }}";
  calendarsId_ = send(t);
}

// The first weather that has a forecast per hour. One with the label goes before the others.
void HaClient::askWeather() {
  JsonDocument t;
  t["type"] = "render_template";
  t["variables"]["label"] = cfg_.haLabel;
  t["template"] =
      "{% set ns = namespace(all=[]) %}"
      "{% for s in states.weather if s.attributes.supported_features | default(0) | int(0) | bitwise_and(2) %}{% set ns.all = ns.all + [s.entity_id] %}{% endfor %}"
      "{{ (ns.all | select('in', label_entities(label)) | list + ns.all | sort + ['']) | first }}";
  weatherEntityId_ = send(t);
}

void HaClient::fetchWeather() {
  weatherAt_ = plat::ms();
  JsonDocument d;
  d["type"] = "call_service";
  d["domain"] = "weather";
  d["service"] = "get_forecasts";
  d["return_response"] = true;
  d["target"]["entity_id"] = weatherEntity_;
  d["service_data"]["type"] = "hourly";
  weatherId_ = send(d);
}

void HaClient::readWeather(JsonArray hours) {
  std::vector<WeatherHour> list;
  for (JsonObject h : hours) {
    WeatherHour w;
    w.at = parseTime(h["datetime"] | "");
    if (!w.at) continue;
    w.wet = isWet(h["condition"] | "", h["precipitation"] | -1.0f, h["precipitation_probability"] | -1.0f, w.snow);
    list.push_back(w);
    if (list.size() >= kWeatherHours) break;
  }
  Lock l(m_.mutex);
  m_.weather = std::move(list);
  m_.changed();
}

void HaClient::fetchCalendar() {
  calendarStale_ = false;
  calendarAt_ = plat::ms();
  {
    Lock l(m_.mutex);
    m_.calendars = calendars_.size();
    if (calendars_.empty()) m_.appointments.clear();
    m_.changed();
  }
  if (calendars_.empty()) return;
  JsonDocument d;
  d["type"] = "call_service";
  d["domain"] = "calendar";
  d["service"] = "get_events";
  d["return_response"] = true;
  for (auto& c : calendars_) d["target"]["entity_id"].add(c.first);
  d["service_data"]["duration"]["days"] = calendarDays_;
  time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  if (t.tm_year > 120) {  // from this morning on. Without a clock: from now on
    char b[24];
    strftime(b, sizeof b, "%Y-%m-%d 00:00:00", &t);
    d["service_data"]["start_date_time"] = b;
  }
  calendarId_ = send(d);
}

void HaClient::readCalendar(JsonObject response) {
  std::vector<Appointment> list;
  for (size_t i = 0; i < calendars_.size(); i++) {
    for (JsonObject e : response[calendars_[i].first]["events"].as<JsonArray>()) {
      Appointment a;
      a.start = parseTime(e["start"] | "", &a.allDay);
      a.end = parseTime(e["end"] | "");
      if (!a.start) continue;
      a.title = e["summary"] | "";
      a.place = e["location"] | "";
      if (a.place.size() > 200) a.place.resize(200);
      a.calendar = calendars_[i].second;
      a.color = i;
      list.push_back(std::move(a));
    }
  }
  sortAppointments(list);
  if (list.size() > kMaxAppointments) list.resize(kMaxAppointments);
  Lock l(m_.mutex);
  m_.appointments = std::move(list);
  m_.calendarLoaded = true;
  m_.calendarWhy.clear();
  m_.changed();
}

void HaClient::applyState(const std::string& id, JsonObject diff, JsonArray removed) {
  Entity* e = nullptr;
  for (auto& x : m_.controls)
    if (x.id == id) e = &x;
  for (auto& x : m_.trackers)
    if (x.id == id) e = &x;
  if (!e) return;
  if (diff["lc"].is<double>()) e->since = (int64_t)diff["lc"].as<double>();
  if (diff["s"].is<const char*>()) e->state = diff["s"].as<const char*>();
  for (JsonVariant r : removed) {
    std::string k = r | "";
    if (k == "latitude" || k == "longitude") e->hasPosition = false;
    if (k == "brightness") e->brightness = -1;
  }
  JsonObject a = diff["a"];
  auto num = [&](const char* key, float& out) {
    if (!a[key].isUnbound()) out = a[key].is<float>() ? a[key].as<float>() : Entity::NAN_F;
  };
  if (a["friendly_name"].is<const char*>()) e->name = a["friendly_name"].as<const char*>();
  if (a["unit_of_measurement"].is<const char*>()) e->unit = a["unit_of_measurement"].as<const char*>();
  if (a["device_class"].is<const char*>()) e->deviceClass = a["device_class"].as<const char*>();
  if (!a["brightness"].isUnbound()) e->brightness = a["brightness"] | -1;
  if (a["supported_color_modes"].is<JsonArray>()) {
    e->dimmable = false;
    for (JsonVariant m : a["supported_color_modes"].as<JsonArray>()) e->dimmable |= (m | std::string("onoff")) != "onoff";
  }
  num("temperature", e->target);
  num("current_temperature", e->current);
  num("volume_level", e->volume);
  num("current_position", e->position);
  if (a["min_temp"].is<float>()) e->minTemp = a["min_temp"];
  if (a["max_temp"].is<float>()) e->maxTemp = a["max_temp"];
  if (a["latitude"].is<double>()) {
    e->lat = a["latitude"];
    e->hasPosition = true;
  }
  if (a["longitude"].is<double>()) e->lon = a["longitude"];
  if (!a["gps_accuracy"].isUnbound()) e->accuracy = a["gps_accuracy"] | 0.0f;
  if (a["user_id"].is<const char*>()) e->user = a["user_id"].as<const char*>();
  if (a["source"].is<const char*>()) e->source = a["source"].as<const char*>();
  if (e->name.empty()) e->name = e->id;
}

void HaClient::handleEntities(JsonObject ev) {
  Lock l(m_.mutex);
  for (JsonPair p : ev["a"].as<JsonObject>()) applyState(p.key().c_str(), p.value(), JsonArray());
  for (JsonPair p : ev["c"].as<JsonObject>()) applyState(p.key().c_str(), p.value()["+"], p.value()["-"]["a"]);
  for (JsonVariant v : ev["r"].as<JsonArray>()) {
    JsonDocument gone;
    gone["s"] = "unavailable";
    applyState(v | "", gone.as<JsonObject>(), JsonArray());
  }
  m_.changed();
}

void HaClient::callService(const std::string& domain, const std::string& service, const std::string& entity,
                           const std::string& dataJson) {
  {
    Lock l(m_.mutex);
    if (m_.ha != HaState::Online) {
      m_.toast = "Home Assistant is not connected";
      m_.changed();
      return;
    }
  }
  later([=, this] {
    JsonDocument d;
    d["type"] = "call_service";
    d["domain"] = domain;
    d["service"] = service;
    d["target"]["entity_id"] = entity;
    JsonDocument data;
    deserializeJson(data, dataJson);
    d["service_data"] = data;
    send(d);
  });
}
