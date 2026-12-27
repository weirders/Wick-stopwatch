#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

#include "alarms.h"
#include "app_link.h"
#include "avatar.h"
#include "agents.h"
#include "config.h"
#include "gfx.h"
#include "ha_client.h"
#include "knife.h"
#include "level.h"
#include "net_scan.h"
#include "safari.h"
#include "shake.h"
#include "map_view.h"
#include "model.h"
#include "movement.h"
#include "page_row.h"
#include "pc_link.h"
#include "pet.h"
#include "reminder.h"
#include "spotter.h"
#include "wifi_joiner.h"
#include "stopwatch.h"
#include "updater.h"
#include "timers.h"
#include "voice_box.h"

struct DeviceStatus {
  int battery = -1;       // percent
  bool charging = false;
  bool plugged = false;   // USB gives power, also when the battery is full
  bool clockValid = false;
  int hour = 0, minute = 0, second = 0, weekday = 0, day = 1, month = 1;
};

// The switches in the settings panel. The first two: should the screen stay on?
struct ScreenSettings {
  bool onPlugged = true, onBattery = false;
  bool awake = false;  // no full sleep on battery
  bool app = false;    // the web app may connect
  bool moves = true;  // buzz and light up when somebody on the map sets off
  int knifeAngle = 15;     // degrees per side, on the page for sharpening
  bool knifeBuzz = true;   // buzz when the blade drifts away from that
  int level = 60;          // how bright, in per cent
  int volume = 100;        // of the timers
  int remind = 10;         // minutes before an appointment, 0: no message
};

using Lock = std::lock_guard<std::mutex>;

class Ui {
 public:
  Ui(Model& m, HaClient& ha, AgentHub& agents, MapView& map, PcLink& pc, VoiceBox& voice, Spotter& spotter, ScanLink& scan, WifiLink& wifi, NetScan& net, const Config& cfg)
      : m_(m), ha_(ha), agents_(agents), map_(map), pc_(pc), voice_(voice), spotter_(spotter), scan_(scan), wifi_(wifi), net_(net), cfg_(cfg) {}
  bool begin();

  // at: when it happened, in plat::ms(). That can be a while ago when drawing took long.
  void touch(bool down, int x, int y, uint32_t at);
  void nextPage(uint32_t at);      // right button, click (also: no, throw this text away). 
  void nextItem(uint32_t at);      // left button, click (also: yes, send this text; start and stop)
  void activate(uint32_t at);      // right button, hold
  void talkStart(uint32_t at);     // left button, hold. at: when it went down
  void talkStop();
  void speakStop(uint32_t at);                // the left button is up again, after a message for a timer
  bool due() const { return !presenting_ && rings() >= 0; }  // the screen has to be on for this
  void speakCancel();
  void stopRinging(bool longer);
  void hushRinging();              // with a button: ends a timer. An alarm only snoozes, because that hand is still asleep
  bool reviewing();                // the user is reading back what was heard
  // While presenting, the two buttons are for the slides and nothing else works. Only a long press on the right one ends it.
  void presentButton(bool left, bool down, uint32_t at);
  bool presenting() const { return presenting_; }
  bool quiet() const { return presenting_ && !own_; }  // no buzz for other things in front of an audience

  void holdBoth(uint32_t ms);      // both buttons are down since so long, 0: they are not. Opens and closes the map
  void setPage(int p);
  void setDevice(const DeviceStatus& d);
  void setMicLevel(int level) { micLevel_ = level; }  // 0..100

  // The web app. ui_app.cpp
  AppLink* app = nullptr;
  void serveApp();                 // call it often, also when the screen is off
  void showApp();                  // after a new picture was drawn
  std::function<void(bool on)> appWanted = [](bool) {};
  std::function<void(int64_t t)> setClock = [](int64_t) {};  // seconds since 1970, when the watch does not know the time
  std::function<std::string()> freeMemory = [] { return std::string(); };

  // New firmware. ui_update.cpp
  Updater* updater = nullptr;
  bool updating() const;           // it is coming in: nothing else works
  bool covered() const;            // that, or a message about it
  void tell(const std::string& title, const std::string& line, bool good);  // a message until somebody touches the watch

  void setSleepy(bool sleepy) { sleepy_ = sleepy; }   // the screen is dimmed
  void greet(bool afterSleep);
  void closeSettings();
  void letGo();                    // forget the touch that is going on

  ScreenSettings screen;
  Stopwatch stopwatch;
  Timers timers;
  Alarms alarms;
  Reminder reminder;
  int64_t wakeIn();                // ms until a timer, an alarm or an appointment needs the watch, or -1
  void keepReminder(Reminder::Save& s);
  PageRow row{"chapbdklnwtrs"};     // see kPages in ui_menu.cpp
  std::function<void()> rowChanged = [] {};
  Knife knife;
  Level level;
  Shake shake;
  float shakeBefore = 0;           // mm/s, to compare with after a repair. 0: nothing kept
  std::function<void()> levelSet = [] {}, shakeKept = [] {};  // these changed, so keep them
  Safari safari;
  std::function<void()> safariChanged = [] {};
  bool measuring() const { return page_ == Measure; }
  void sensors(bool on) { lit_ = on, sensorsFor(on ? page_ : -1); }  // the screen went on or off: only measure what can be seen
  bool motion = true;              // there is a motion sensor
  Pet pet;                         // who Wick is, and how he feels. Only the task that draws may use it
  bool forPc() const { return page_ == Remote; }
  bool timing() const {
    return (page_ == Timer && stopwatch.running()) || (page_ == Countdown && (timers.running() || voice_.state() != VoiceBox::State::Idle)) || (page_ == Alarm && voice_.state() != VoiceBox::State::Idle);
  }
  bool typing() const { return wifiPage_ == WifiPage::Type; }  // a password: nothing of it may be written down
  std::pair<int, int> keyPlace(char c) const;                  // of the keyboard as it is now, for tests
  static constexpr char kShift = 1, kErase = 2, kSwap = 3, kJoin = 4, kBack = 5;  // keys that are no letters
  bool scanning() const { return scanOn_; }           // looks for trackers and networks, only while its page is open. Also with the screen off
  void redPressed();                                  // switches the screen off or on. A finger that slips meanwhile may not end a scan
  std::function<void(bool on)> scanRuns = [](bool) {};  // to know after a restart that it was one
  void scanWasCut() { scanEnded(ScanEnd::Restart, 0, 0); }
  std::string version;                                // of the firmware, for the settings
  void inTheDark();                                   // instead of update() while the screen is off: a scan goes on
  bool sharpening() const { return page_ == Sharpen && knife.active(); }
  std::function<void()> screenChanged = [] {};        // the user turned a switch: keep it

  bool update();                   // redraws if needed, true when the canvas changed
  M5Canvas& canvas() { return c_; }
  std::function<void(int ms)> buzz = [](int) {};
  std::function<void(const char* what)> note = [](const char*) {};  // a gesture was understood, for the log
  std::function<void()> restart = [] {};  // the whole watch, on request
  std::function<void()> wake = [] {};  // an agent asks something, so the screen should be on
  enum { Home, Controls, Agents, Remote, Calendar, Sharpen, Measure, Nearby, Network, Countdown, Timer, Alarm, App, kCycle, Map = kCycle };  // the map is not in the row of pages
  int page() const { return page_; }
  static constexpr const char* kPageIds = "chapdklnwtsrbm";  // a letter for each of these, for the order of the pages

 private:
  enum FontId { Small, Medium, Large, Icon, Digits, kFonts };
  void font(FontId f, uint32_t color);
  void text(const std::string& s, int x, int y, int maxWidth, FontId f, uint32_t color, textdatum_t d = middle_center);
  std::string fitText(const std::string& s, int maxWidth);
  std::vector<std::string> wrap(const std::string& s, int maxWidth);
  void drawHome();
  void drawControls();
  void drawDial();
  void drawTimer();
  void drawSharpen();
  // ui_measure.cpp
  void drawMeasure();
  void drawLevel();
  void drawCalibration();
  void drawShake();
  void tapMeasure(int x, int y);
  void measureMain();              // zero, or keep
  void watchMeasure();
  void sensorsFor(int page);
  void drawRemote();
  void drawPresent();
  void startPresenting();
  void stopPresenting();
  void watchPc();
  int remoteAt(int x, int y) const;
  void remoteKey(int which);
  void knock(int ms);              // a buzz that also counts while presenting
  void zeroKnife();
  void changeKnifeAngle(int step);
  void watchKnife();
  void drawCalendar();
  void drawAppointment(const Appointment& a);
  void drawRemind();
  int appointmentAt(int y) const;
  void drawDigits(const std::string& s, int y, uint32_t color, int cx = kScreen / 2);
  void startStop(uint32_t at);
  void lapOrReset(uint32_t at);
  void lookForMoves();
  bool isMe(const Entity& e) const;
  void raiseAlert();
  void ringDoor(const Entity& e);
  void drawAlert();
  int* scroller();
  void drawMap();
  void drawBack();
  void stepPage(int step);
  void openMap(int from);
  void leaveMap();
  int pullTop() const;
  void scrollBy(float dy);
  void drawAgents();
  void drawTalk(uint32_t tone, Hat hat);
  void drawAsk(const Ask& a);
  int drawText(const std::string& s, int top, int bottom);
  void drawButtons(const char* no, const char* yes, uint32_t tone);
  const Ask* currentAsk() const;
  int buttonAt(int x, int y) const;  // -1 left, 1 right, 0 neither
  void drawNotice();
  void drawSettings();
  void flip(int row);
  void drawDots();
  void tap(int x, int y);
  void longPress(int x, int y);
  void tapEntity(const std::string& id);
  bool openDial(const std::string& id);
  void sendDial();
  void fitMap();
  void nextPerson();
  // ui_app.cpp
  void drawApp();
  bool tapApp(int x, int y);       // true: the switch changed, keep it
  void switchApp();
  bool askingApp() const;
  std::string appState();
  void appCommand(const std::string& json);
  void tellApp(const char* kind, const std::string& title, const std::string& line);
  static constexpr uint32_t kMapHoldMs = 10000;
  static constexpr int kFaintest = 5;
  // ui_menu.cpp
  bool canOpenMenu() const;
  void openMenu();
  void closeMenu();
  void drawMenu();
  void menuTouch(bool down, int x, int y);
  void watchMenu();
  void menuTap(int x, int y);
  int menuAt(int x, int y) const;
  void menuNext();
  void menuGo(int i);
  int pageAfter(int page, int step) const;
  // ui_alarm.cpp
  void drawAlarms();
  void drawOneAlarm();
  void tapAlarms(int x, int y);
  void tapOneAlarm(int x, int y);
  void newAlarm();
  void openAlarm(int i);
  void closeAlarm();
  void alarmDone();
  void setAlarm(int minutes, int days);
  bool closesToAlarms() const { return alarmOpen_ >= 0; }
  void drawAlarmRings(int i);
  std::string alarmLine() const;   // for the clock
  int rings() const;               // the place of the message that goes with what rings, or -1
  // ui_timers.cpp
  void drawTurnRing(float deg, int dots);
  void drawLowButtons(const char* no, const char* yes, uint32_t tone);
  int lowButtonAt(int x, int y) const;
  bool drawVoiceLine(int y, bool message);
  bool turnsRing() const;
  void timerRows(int n, int& top, int& step, int& height) const;
  bool drawUpdate();
  void uncover();
  void drawTimers();
  void drawOneTimer();
  void tapTimers(int x, int y, uint32_t at);
  void tapOneTimer(int x, int y, uint32_t at);
  void newTimer();
  void openTimer(int i);
  void closeTimer();
  bool closesToList() const { return timerOpen_ >= 0 && timers.count() > (timerFresh_ ? 1 : 0); }
  void toggleTimer(int i, uint32_t at);
  void startTimer(uint32_t at);
  void speak(int place, uint32_t backMs);
  bool turnsTimer(int dx, int dy) const;
  void turnTimer(int x, int y);
  bool ringing() const;            // the screen shows that a timer ran out
  void watchTimers();
  void drawRinging();
  void tapRinging(int x, int y);
  std::string timerLine() const;   // for the clock
  // ui_nearby.cpp
  enum class Near { Start, Log, Radar, List, Details, Follow, Safari, Monster };
  void drawNearby();
  void drawRadar();
  void drawNearList();
  void drawDetails();
  void drawFollow();
  void openFollow();
  void drawNearLog();
  void tapNearby(int x, int y);
  void watchNearby();
  void startScan();
  enum class ScanEnd { Stop, Page, Battery, Restart };
  void stopScan(ScanEnd why);
  void scanEnded(ScanEnd why, uint32_t ms, int found);
  void refreshNear();
  bool lookAround();               // what a scan needs, also with the screen off. False: it had to stop
  bool nearBack();                 // one step back, false on the first screen
  // ui_safari.cpp
  struct Picture {
    std::unique_ptr<M5Canvas> image;
    bool color = false;            // not the shadow
  };
  std::string safariLine() const;
  void lookForMonsters();
  bool catching() const;           // the moment that a new one is caught is on the screen
  void nextCaught();
  void drawCaught();
  void tapCaught();
  void openSafari();
  void closeSafari();
  void openMonster(int at);
  M5Canvas* pictureOf(int monster);
  void drawSafari();
  void drawMonster();
  void tapSafari(int x, int y);
  std::vector<const Found*> nearRows() const;
  std::string nearLine(const Found& f) const;
  // ui_network.cpp
  void startNetwork();
  bool networkBack();
  bool networkEmpty() const;
  void watchNetwork();
  void drawPill(const std::string& s, uint32_t color, float part);  // the button at the bottom. part: how far, 0: no line
  void drawNetwork();
  void drawNetHost();
  void networkMain();
  void tapNetwork(int x, int y);
  // ui_wifi.cpp
  enum class WifiPage { Closed, List, Net, Type, Wait };
  enum class Keys { Small, Large, Signs, More };
  void openWifi();
  void closeWifi();
  void wifiBack();
  void joinWifi();
  void watchWifi();
  void drawWifi();
  void drawWifiWait();
  void drawKeyboard();
  void tapWifi(int x, int y);
  void typePassword(bool keep);
  void typeTouch(bool down, int x, int y);
  // ui_wick.cpp
  void play(Clip c, bool big = false, int rounds = 1);
  bool playing() const;
  Clip clip(bool& his) const;      // his: what he does by himself as a pet
  void livePet();
  bool onWick(int x, int y) const;
  void drawWick(int cx, int cy, int size, Hat hat = Hat::None);
  void react();
  void sendHeard();
  void cancelHeard();
  Hat homeHat() const;
  static constexpr int64_t kLongOpenS = 10 * 60, kRainSoonS = 3 * 3600;
  Clip dayClip() const;            // what this day brings, Clip::Count: nothing now
  std::string dayLine() const;
  bool blocked() const;            // a notice (setup, login) covers the pages
  int rowAt(int y) const;
  int maxScroll(int rows) const;

  Model& m_;
  HaClient& ha_;
  AgentHub& agents_;
  MapView& map_;
  PcLink& pc_;
  VoiceBox& voice_;
  Spotter& spotter_;
  ScanLink& scan_;
  WifiLink& wifi_;
  NetScan& net_;
  const Config& cfg_;
  M5Canvas c_;
  std::unique_ptr<lgfx::VLWfont> fonts_[kFonts];
  std::unique_ptr<lgfx::PointerWrapper> data_[kFonts];

  DeviceStatus dev_;
  int page_ = Home, mapFrom_ = Home;
  uint32_t rightAt_ = 0;                            // the last click
  bool bothDone_ = false;
  bool dirty_ = true;
  unsigned seen_ = ~0u;
  uint32_t lastFrame_ = 0;
  int micLevel_ = 0;

  bool down_ = false, moved_ = false, held_ = false;
  int x0_ = 0, y0_ = 0, lx_ = 0, ly_ = 0;
  uint32_t downAt_ = 0;
  bool across_ = false;                            // this movement goes sideways, decided once when it starts
  int scroll0_ = 0;
  float speed_ = 0, rest_ = 0;                     // up and down in dots per ms, and what is left of a dot
  uint32_t movedAt_ = 0, coastAt_ = 0;             // coastAt_: the list still rolls after the finger let go
  int coastPos_ = 0;
  bool caught_ = false;                            // this touch stopped a rolling list

  // The settings panel comes down over the page. open: 0 = away, 1 = covers the screen.
  bool panel_ = false, pulling_ = false, canPull_ = false;
  float panelOpen_ = 0;
  int panelFocus_ = -1;
  int sliding_ = -1;                               // the row with the slider that is being moved
  void slide(int row, int x);
  void drawSlider(int row, int y, int value, int lo, int hi);

  int scroll_ = 0, focus_ = -1;
  int lapScroll_ = 0;
  int timerOpen_ = -1, timerField_ = 1;           // the timer that is open, and hours, minutes or seconds
  bool timerFresh_ = false, timerTurning_ = false;  // fresh: just made, nothing done with it. turning: a finger goes along the edge
  float timerAngle_ = 0, timerRest_ = 0;
  uint32_t trashAt_ = 0;                          // the first tap on the bin
  bool lit_ = true;                               // the screen
  bool appLinked_ = false, appAsked_ = false, appTouch_ = false;
  AppLink::Phase appPhase_ = AppLink::Phase::Off;
  std::string appSaw_;                            // the state that the app has
  uint32_t appAt_ = 0;
  int ringShown_ = -1;                            // the timer that rings, or behind those the alarm
  int alarmOpen_ = -1, alarmField_ = 0;           // hour or minute
  bool alarmFresh_ = false;                       // just made, nothing done with it
  bool menu_ = false, menuEdit_ = false, canMenu_ = false, menuDown_ = false, menuMoved_ = false, menuHeld_ = false;
  bool menuSkip_ = false;                         // the finger that opened it is still there
  uint32_t menuAt_ = 0, menuDownAt_ = 0;
  int menuFocus_ = 0, menuDrag_ = -1;             // the icon that a finger carries
  int menuX_ = 0, menuY_ = 0;
  uint32_t ringSince_ = 0, ringBuzzAt_ = 0;
  Knife::State knifeWas_ = Knife::Off;
  bool shaking_ = false;                          // the page for measuring shows the shaking, not the level
  bool wasLevel_ = false;
  uint32_t measureFrom_ = 0, levelAt_ = 0, calibratedAt_ = 0;
  float tiltShown_ = 0;
  float knifeShown_ = 0;                          // rounded to half degrees
  uint32_t knifeOffAt_ = 0, knifeBuzzAt_ = 0;     // drifted away since, and the last time it said so
  std::string newsTitle_, newsLine_;
  bool newsGood_ = false;
  uint32_t newsAt_ = 0;
  bool coverTouch_ = false;
  std::vector<NetHost> netHosts_;
  uint32_t netOpen_ = 0, netSeen_ = 0, netAt_ = 0;  // netOpen_: the address of the device whose details are open
  int netScroll_ = 0, netDetailScroll_ = 0;
  bool scanOn_ = false;
  std::string darkLine_, scanLast_, scanWhy_;  // about the last one, for the first screen
  uint32_t scanEndAt_ = 0, darkFrom_ = 0, darkTill_ = 0, darkLineAt_ = 0;
  int scanFound_ = 0;
  Near near_ = Near::Start;
  SpotGroup nearGroup_ = SpotGroup::Special;
  std::vector<Found> nearAll_;                    // as they are on the screen, so the list does not move under a finger
  uint32_t nearAt_ = 0, clearAt_ = 0, trendAt_ = 0, scanFrom_ = 0, safariAt_ = 0, safariSaved_ = 0, darkAt_ = 0;
  int nearScroll_ = 0, detailScroll_ = 0, safariScroll_ = 0;
  std::vector<int> newOnes_;       // new monsters that still get their moment
  uint32_t caughtAt_ = 0, monsterFrom_ = 0;
  int caughtShown_ = 0, monsterAt_ = 0;
  std::vector<Picture> pictures_;
  Found follow_;
  float trendFrom_ = 0;
  int trend_ = 0;                                 // 1 the signal gets stronger
  WifiPage wifiPage_ = WifiPage::Closed;
  std::vector<WifiNet> wifiNets_;
  WifiNet wifiNet_;                               // the one that is open
  JoinState wifiWas_ = JoinState::Off;
  int wifiScroll_ = 0;
  uint32_t wifiAt_ = 0, keyAt_ = 0, typedAt_ = 0, shiftAt_ = 0;
  std::string typed_;                             // the password
  Keys keys_ = Keys::Small;
  bool keysStay_ = false;
  char keyDown_ = 0;
  int calScroll_ = 0, calDay_ = 0;
  bool calToNow_ = false;
  struct CalRow { int top, height, index; };      // index -1: the name of a day
  std::vector<CalRow> calRows_;                   // as they were drawn last
  std::vector<Appointment> calList_;
  int calOpen_ = -1;                              // the one that fills the screen
  bool presenting_ = false, own_ = false;
  uint32_t presentFrom_ = 0, exitFrom_ = 0;       // exitFrom_: the right button is down since
  uint32_t slideAt_ = 0;                          // the last press, and how it went
  int slideStep_ = 0;
  bool slideSent_ = false;
  PcState pcWas_ = PcState::Off;
  uint32_t pcAskedAt_ = 0;
  uint32_t pcLeftAt_ = 0, repeatAt_ = 0;          // the page was left; when the volume goes one further
  int repeatKey_ = -1, pressedKey_ = -1;          // the last one lights up for a moment
  uint32_t pressedAt_ = 0;
  int chatScroll_ = 0, chatHeight_ = 0;
  std::string dialId_;
  float dialValue_ = 0, dialMin_ = 0, dialMax_ = 100, dialStep_ = 1;
  bool dialDragging_ = false;
  std::string confirmId_;
  uint32_t confirmUntil_ = 0;
  int person_ = -1;
  bool mapFitted_ = false;
  Movement movement_;
  std::vector<std::string> movers_;               // set off, but not told yet
  std::string alertId_, alertWho_;                // the message on the screen
  uint32_t alertAt_ = 0, buzzAt_ = 0;
  int buzzes_ = 0;                                // still to come
  enum class Alert : uint8_t { Move, Door, Soon } alert_ = Alert::Move;  // somebody sets off, the bell, an appointment
  std::vector<Reminder::Item> soon_;              // the appointments of that message
  uint32_t soonAt_ = 0;                           // the last time it looked for them
  std::vector<Reminder::Item> comingUp() const;
  uint32_t rangAt_ = 0;                           // the bell rang, but it is not on the screen yet
  Clip shot_ = Clip::Idle, clip_ = Clip::Count;   // the passing moment, and what Wick does otherwise
  bool shotBig_ = false, wasPlaying_ = false, sleepy_ = false;
  uint32_t shotAt_ = 0, shotMs_ = 0, clipAt_ = 0, busyAt_ = 0;
  NetState lastNet_ = NetState::WifiConnecting;
  std::map<std::string, std::string> states_;     // entity -> state in the last picture
  std::set<std::string> busyChats_;
  std::string tapped_, note_;                     // the entity that was switched here, and a line that goes with a moment
  Hat shotHat_ = Hat::None;
  uint32_t tappedAt_ = 0;
  bool wasBusy_ = false;
  Talk lastTalk_ = Talk::None;
  std::string busyChat_, askId_;   // the question that was seen last
  std::set<std::string> hidden_;   // questions the user put aside
  uint32_t askAt_ = 0;
  std::string toast_;
  uint32_t toastUntil_ = 0;
};
