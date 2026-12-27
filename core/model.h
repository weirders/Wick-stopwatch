// Everything the screens show. Written by the network tasks, read by the UI; lock `mutex` for both.
#pragma once
#include <mutex>
#include <string>
#include <vector>

#include "appointments.h"
#include "weather.h"

struct Entity {
  std::string id, name, state, unit, deviceClass;
  int brightness = -1;      // 0..255, -1 when unknown or off
  bool dimmable = false;
  float target = NAN_F, current = NAN_F, minTemp = 7, maxTemp = 35;  // climate
  float volume = NAN_F;     // media_player, 0..1
  float position = NAN_F;   // cover, 0..100
  double lat = 0, lon = 0;
  bool hasPosition = false;
  float accuracy = 0;       // of the position, in metres. 0: unknown
  int64_t since = 0;        // when it got this state, seconds since 1970. 0: unknown
  std::string user, source; // person: the Home Assistant account, and the tracker that gives the position

  static constexpr float NAN_F = __builtin_nanf("");
  std::string domain() const { return id.substr(0, id.find('.')); }
  bool available() const { return !state.empty() && state != "unavailable" && state != "unknown"; }
  bool isOn() const {
    return state == "on" || state == "open" || state == "opening" || state == "unlocked" || state == "playing" ||
           state == "heat" || state == "cool" || state == "heat_cool" || state == "auto";
  }
};

struct ChatLine {
  bool me;
  std::string text;
};

// A Claude Code session or a Hermes session. Without any of these, an agent has one entry with an id of one letter.
struct Chat {
  std::string id, agent, title;
  bool busy = false;
};

// Something an agent waits for, such as permission to run a command.
struct Ask {
  std::string id, chat, title, text;
  bool answer = false;  // can be answered here; otherwise only on the computer
};

enum class Talk { None, Listening, Reading, Review };  // Review: the user reads back what was heard
enum class LinkState { NotSetUp, Offline, Online, Denied };

enum class HaState { NotSetUp, Offline, Connecting, Online, BadToken };
enum class NetState { NoConfig, WifiConnecting, WifiFailed, TailscaleConnecting, NeedsLogin, TailscaleFailed, Ready };

struct Model {
  std::mutex mutex;
  NetState net = NetState::WifiConnecting;
  std::string report;         // why the watch restarted, lines of text. Covers everything until it is empty
  int wifiReason = 0;         // the last reason for losing Wi-Fi, see wifi_err_reason_t
  std::string loginUrl;       // Tailscale login page, shown as a QR code
  HaState ha = HaState::Offline;
  std::string haWhy, hermesWhy, claudeWhy;  // why the last try to connect failed
  bool listLoaded = false;    // the labelled entities are known (maybe none)
  std::vector<Entity> controls;  // in the order Home Assistant gave them
  std::vector<Entity> trackers;  // people and labelled device trackers
  double homeLat = 0, homeLon = 0;
  bool hasHome = false;
  std::string haUser;            // the account that ha_token belongs to
  int calendars = -1;            // how many Home Assistant has for the watch, -1: not known yet
  bool calendarLoaded = false;
  std::string calendarWhy;       // why the last try to read it failed
  std::vector<Appointment> appointments;  // in order of time
  std::vector<WeatherHour> weather;       // the coming hours, empty: not known
  LinkState hermes = LinkState::NotSetUp, claude = LinkState::NotSetUp;
  std::vector<Chat> chats;
  int chat = 0;                  // the open chat
  std::vector<ChatLine> lines;   // of the open chat
  std::vector<Ask> asks;
  Talk talk = Talk::None;
  bool micReady = true;          // false: the microphone is still starting, speaking now is too early
  std::string heard;             // what the speech recognition made of the recording
  bool heardNothing = false;     // goes with the toast about that
  std::string toast;          // short message for the user
  unsigned version = 0;       // goes up with every change

  void changed() { version++; }
  // The agent of the open chat.
  LinkState link() const {
    if (chat >= (int)chats.size()) return LinkState::NotSetUp;
    return chats[chat].agent == "Hermes" ? hermes : claude;
  }
};
