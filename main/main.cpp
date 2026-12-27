#include <M5Unified.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_netif_sntp.h>
#include <driver/rtc_io.h>
#include <esp_attr.h>
#include <esp_app_desc.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <lgfx/v1/touch/Touch_CSTxxx.hpp>
#include <nvs_flash.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "bridge_client.h"
#include "hermes_client.h"
#include "input.h"
#include "keyboard.h"
#include "platform.h"
#include "platform_esp.h"
#include "recorder.h"
#include "red_button.h"
#include "report.h"
#include "scanner.h"
#include "net_world.h"
#include "screen_power.h"
#include "settings.h"
#include "speaker.h"
#include "ui.h"
#include "updates.h"
#include "usb_drive.h"

static constexpr int kShift = 4;  // so far the picture moves on a screen that stays on, see ScreenPower
static constexpr uint32_t kShiftEveryMs = 60000;
static constexpr uint32_t kLightMs = 3000;  // the green light shows that the watch starts
static constexpr uint32_t kPetSaveMs = 10 * 60 * 1000;    // not more often, because flash wears out
static constexpr uint32_t kTrialMs = 60000, kTrialOnlineMs = 10000;  // new firmware works when it got this far
static constexpr uint32_t kAfterRedMs = 500;  // so long after the red button the others do nothing
static constexpr uint32_t kTailMs = 250;  // the button is often let go during the last word

static Config config;
static Model model;
static std::atomic<bool> batteryLow{false};
static std::atomic<bool> wifiUp{false}, online{false}, timeCame{false};
static std::atomic<bool> netPaused{false}, netBack{false};  // for Bluetooth, see pauseNet()

static std::atomic<microlink_t*> tailnet{nullptr};

static void setNet(NetState s, const std::string& url = "") {
  std::lock_guard<std::mutex> l(model.mutex);
  if (model.net == s && model.loginUrl == url) return;
  model.net = s;
  model.loginUrl = url;
  model.changed();
}

// ---- Wi-Fi and Tailscale ---------------------------------------------------------------------

// The WifiJoiner in core/ says what to do, from the main loop.
static struct : WifiRadio {
  bool scan() override { return esp_wifi_scan_start(nullptr, false) == ESP_OK; }
  bool connect(const std::string& name, const std::string& password) override {
    wifi_config_t w = {};
    memcpy(w.sta.ssid, name.data(), std::min(name.size(), sizeof w.sta.ssid));
    memcpy(w.sta.password, password.data(), std::min(password.size(), sizeof w.sta.password));
    w.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;  // the strongest one of that name
    w.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    esp_err_t e = esp_wifi_set_config(WIFI_IF_STA, &w);
    if (e == ESP_OK) e = esp_wifi_connect();
    if (e != ESP_OK) plat::log("wifi: could not start to connect, %d", e);
    return e == ESP_OK;
  }
  void drop() override { esp_wifi_disconnect(); }
} radio;
static WifiJoiner joiner(radio);

static void takeScan() {
  std::vector<WifiNet> seen;
  uint16_t n = 0;
  esp_wifi_scan_get_ap_num(&n);
  for (wifi_ap_record_t a; n && esp_wifi_scan_get_ap_record(&a) == ESP_OK; n--) {
    WifiNet w;
    w.name = std::string((const char*)a.ssid, strnlen((const char*)a.ssid, 32));
    w.rssi = std::min<int>(a.rssi, 0);
    switch (a.authmode) {
      case WIFI_AUTH_OPEN: case WIFI_AUTH_OWE: w.lock = WifiNet::Open; break;
      case WIFI_AUTH_ENTERPRISE: case WIFI_AUTH_WPA3_ENTERPRISE: case WIFI_AUTH_WPA2_WPA3_ENTERPRISE: w.lock = WifiNet::Company; break;
      default: w.lock = WifiNet::Password;
    }
    seen.push_back(w);
  }
  esp_wifi_clear_ap_list();
  joiner.scanned(std::move(seen));
}

static void onWifi(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    if (netPaused) scannerWifi(true);  // it only started to look around
    else joiner.pause(false);
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
    if (!netPaused) takeScan();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    wifiUp = online = false;
    if (netPaused) return;
    const int reason = ((wifi_event_sta_disconnected_t*)data)->reason;
    plat::log("wifi: disconnected, reason %d", reason);
    joiner.disconnected(reason);
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    static uint8_t last[33];
    wifi_ap_record_t a;
    if (esp_wifi_sta_get_ap_info(&a) == ESP_OK) {
      if (last[0] && memcmp(last, a.ssid, sizeof last)) netBack = true;  // another network, so the old connections are dead
      memcpy(last, a.ssid, sizeof last);
    }
    wifiUp = true;
    joiner.connected();
  }
}

static void joinWifi(uint32_t now) {
  joiner.step(now);
  WifiJoiner::Save s;
  if (joiner.takeSave(s)) saveWifi(s);
  memset(&s, 0, sizeof s);
  if (netPaused || wifiUp || !config.valid()) return;
  const bool lost = joiner.lost();
  {
    std::lock_guard<std::mutex> l(model.mutex);
    model.wifiReason = joiner.reason();
  }
  setNet(lost ? NetState::WifiFailed : NetState::WifiConnecting);
}

static void startWifi() {
  ESP_ERROR_CHECK(esp_netif_init());
  esp_netif_create_default_wifi_sta();
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&init));
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onWifi, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onWifi, nullptr);
  static WifiJoiner::Save known;
  joiner.begin(config.wifiSsid, config.wifiPassword, loadWifi(known) ? &known : nullptr);
  memset(&known, 0, sizeof known);
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_wifi_set_mode(WIFI_MODE_STA);
  esp_wifi_set_country_code("NL", true);  // channels 12 and 13 too. A network that says it is elsewhere goes before this
  esp_wifi_start();
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
  esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
  sntp.start = true;
  sntp.sync_cb = [](timeval*) { timeCame = true; };
  esp_netif_sntp_init(&sntp);
}

// Wi-Fi, and Tailscale with it, makes room for Bluetooth while the page of the PC is open, and stays off while the watch looks
// around. True when that worked.
static bool pauseNet(bool pause) {
  netPaused = pause;
  if (pause) {
    wifiUp = online = false;
    joiner.pause(true);
    scannerWifi(false);
    esp_wifi_stop();
    setNet(NetState::WifiConnecting);
    plat::log("wifi: paused");
    return true;
  }
  netBack = true;
  joiner.pause(true);  // until it has started
  scannerWifi(false);
  esp_wifi_stop();  // it may run for the scanner, without a connection
  if (esp_err_t e = esp_wifi_start(); e != ESP_OK) {
    plat::log("wifi: did not start again, %d", e);
    netPaused = true;
    return false;
  }
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
  return true;
}

static void networkTask() {
  setNet(NetState::WifiConnecting);
  while (!wifiUp) plat::sleepMs(100);
  if (!config.tailscale) {
    for (;;) {
      online = wifiUp.load();
      if (online) setNet(NetState::Ready);
      plat::sleepMs(500);
    }
  }
  setNet(NetState::TailscaleConnecting);
  microlink_config_t mc = {};
  mc.auth_key = config.tailscaleAuthKey.c_str();  // empty: the screen shows a QR code to log in
  mc.device_name = config.tailscaleName.c_str();
  // The watch opens the path to one device first. The agents are used the most. A name gives 0: no preference.
  for (const std::string& host : {config.hermes.host, config.bridgeHost, config.haHost})
    if (!mc.priority_peer_ip && !host.empty()) mc.priority_peer_ip = microlink_parse_ip(host.c_str());
  microlink_t* ml = microlink_init(&mc);
  if (!ml || microlink_start(ml) != ESP_OK) {
    setNet(NetState::TailscaleFailed);
    return;
  }
  setTailnet(ml);
  tailnet = ml;
  netBack = false;
  for (;;) {
    char url[256] = "";
    if (wifiUp && netBack.exchange(false)) microlink_rebind(ml);  // its old connections are dead
    switch (microlink_get_state(ml)) {
      case ML_STATE_CONNECTED:
        online = wifiUp.load();
        if (online) setNet(NetState::Ready);
        break;
      case ML_STATE_NEEDS_LOGIN:
        online = false;
        if (!wifiUp) break;
        microlink_get_auth_url(ml, url, sizeof url);
        setNet(NetState::NeedsLogin, url);
        break;
      case ML_STATE_AUTH_FAILED:
        online = false;
        if (wifiUp) setNet(NetState::TailscaleFailed);
        break;
      default:
        online = false;
        if (wifiUp) setNet(NetState::TailscaleConnecting);
    }
    plat::sleepMs(500);
  }
}

// ---- Buttons, touch, microphone, power -------------------------------------------------------

// Hardware v1.0 has another touch chip than v1.1 (CST9217). In case M5GFX picked the wrong one.
static void addNewTouchChip() {
  auto known = M5.Display.touch();
  if (known && M5.In_I2C.scanID(known->config().i2c_addr)) return;
  if (!M5.In_I2C.scanID(0x5A)) return;
  static lgfx::Touch_CST9217 touch;
  auto cfg = touch.config();
  cfg.i2c_port = M5.In_I2C.getPort();
  cfg.pin_sda = M5.In_I2C.getSDA();
  cfg.pin_scl = M5.In_I2C.getSCL();
  cfg.freq = 400000;
  cfg.bus_shared = false;  // with the screen. Otherwise reading touch would interrupt a picture that is being sent
  cfg.x_max = cfg.y_max = kScreen - 1;
  touch.config(cfg);
  if (!touch.init()) return;
  M5.Display.panel()->setTouch(&touch);
  M5.Touch.begin(&M5.Display);
  plat::log("touch: CST9217");
}

// A timer has to wake the watch. The clock of a sleeping chip can be off by a few per cent, so it wakes too early and sleeps
// again when there is much time left.
static constexpr int64_t kNoSleepMs = 60000;  // a timer that runs out sooner keeps the watch awake
static bool timerSoon(int64_t next) { return next >= 0 && next < kNoSleepMs; }

static void deepSleep(int64_t nextTimer) {
  firmwareWorks();
  if (nextTimer >= 0) esp_sleep_enable_timer_wakeup(std::max<int64_t>(nextTimer - nextTimer / 25 - 12000, 1000) * 1000);
  recorder::off();
  keyboardSleep();
  M5.Display.sleep();
  esp_wifi_stop();
  red::light(false);
  if (!red::armToWake()) {  // then the two side buttons have to do it. They pull to ground
    for (gpio_num_t pin : {GPIO_NUM_1, GPIO_NUM_2}) {
      rtc_gpio_pullup_en(pin);
      rtc_gpio_pulldown_dis(pin);
    }
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    esp_sleep_enable_ext1_wakeup((1ULL << GPIO_NUM_1) | (1ULL << GPIO_NUM_2), ESP_EXT1_WAKEUP_ANY_LOW);
  }
  esp_deep_sleep_start();
}

// Survives full sleep and a restart, so the stopwatch goes on.
RTC_NOINIT_ATTR static Stopwatch::Save keptStopwatch;

static int64_t epochMs() {
  timeval t;
  gettimeofday(&t, nullptr);
  return t.tv_sec * 1000LL + t.tv_usec / 1000;
}

static DeviceStatus deviceStatus() {
  DeviceStatus d;
  d.battery = M5.Power.getBatteryLevel();
  d.charging = M5.Power.isCharging() == m5::Power_Class::is_charging;
  // The same limit as in M5Stack's own firmware. Two equal readings in a row, because one can fail.
  static bool plugged = false, last = false, first = true;
  bool usb = M5.Power.getVBUSVoltage() > 4000;
  if (first || usb == last) plugged = usb;
  first = false, last = usb;
  d.plugged = plugged;
  time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  d.clockValid = t.tm_year > 120;
  d.hour = t.tm_hour, d.minute = t.tm_min, d.second = t.tm_sec;
  d.weekday = t.tm_wday, d.day = t.tm_mday, d.month = t.tm_mon + 1;
  return d;
}

extern "C" void app_main() {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    err = nvs_flash_init();
  }
  ESP_ERROR_CHECK(err);
  ESP_ERROR_CHECK(esp_event_loop_create_default());

  auto cfg = M5.config();
  M5.begin(cfg);
  M5.BtnA.setHoldThresh(300);
  addNewTouchChip();
  red::begin();
  red::light(true);
  bool configured = loadSettings(config);
  setenv("TZ", config.timezone.c_str(), 1);
  tzset();
  if (usbDriveAsked()) usbDrive();  // does not come back

  static HaClient ha(model, config);
  static MapView map(config.tileUrl);
  static AgentHub agents(model);
  static HermesClient hermes(agents, config);
  static BridgeClient bridge(agents, config);
  startSettingsPort([] { return hermes.lastSound(); }, input::sendLog);
  if (config.hasHermes()) agents.add(Agent::Hermes, hermes);
  if (config.hasBridge()) agents.add(Agent::Claude, bridge);
  static NetScan netScan(netWorld());
  static Ui ui(model, ha, agents, map, keyboard(), voiceBox(), spotter(), scanner(), joiner, netScan, config);
  if (!ui.begin()) {
    M5.Display.println("Out of memory");
    return;
  }
  uint32_t buzzUntil = 0;
  loadScreen(ui.screen);
  voiceBox().volume(ui.screen.volume);
  PetSave petSave;
  ui.pet.begin(loadPet(petSave) ? &petSave : nullptr);
  ui.screenChanged = [] { saveScreen(ui.screen); };
  ui.buzz = [&](int ms) {
    if (ui.quiet()) return;
    M5.Power.setVibration(140);
    buzzUntil = plat::ms() + ms;
  };
  ui.note = [](const char* what) { input::note(what); };
  model.report = restartReport();
  ui.updater = &updater();
  static AppLink link(appRadio());
  if (static AppLink::Save k; loadApp(k)) link.restore(k);
  appRadioFor(link);
  ui.app = &link;
  ui.appWanted = [](bool on) {
    static bool runs = false;
    if (on && !runs) runs = true, plat::spawn("app", 12288, [] { link.run(); });
    appRadio().want(on);
  };
  ui.setClock = [](int64_t t) {
    if (t < 1700000000 || t > 4000000000) return;
    const timeval v = {(time_t)t, 0};
    settimeofday(&v, nullptr);
    timeCame = true;
  };
  ui.freeMemory = [] {
    return std::to_string(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 8192 * 8) + "/" +
           std::to_string(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 8192 * 8) + " KB";
  };
  switch (updateResult()) {
    case UpdateResult::Updated: ui.tell("I have a new version", "Everything you had is still here.", true); break;
    case UpdateResult::WentBack: ui.tell("Back to the old version", "The new one did not start well.", false); break;
    case UpdateResult::None: break;
  }
  auto startNetwork = [] {
    startWifi();
    // Not with spawn: MicroLink writes its keys to flash.
    xTaskCreate([](void*) { networkTask(); vTaskDelete(nullptr); }, "network", 8192, nullptr, 4, nullptr);
    plat::spawn("ha", 16384, [] { ha.run([] { return online.load(); }); });
    if (config.hasHermes()) {
      plat::spawn("hermes", 16384, [] { hermes.run([] { return online.load(); }); });
      plat::spawn("hermes-http", 16384, [] { hermes.runHttp(); });
    }
    if (config.hasBridge()) plat::spawn("bridge", 16384, [] { bridge.run([] { return online.load(); }); });
    startUpdates([] { return wifiUp && !netPaused; }, [&ui = ui, &hub = model]() -> std::string {
      std::lock_guard<std::mutex> l(hub.mutex);
      if (hub.talk != Talk::None) return "somebody is talking to the watch";
      if (ui.presenting() || ui.forPc()) return "the watch is on the page of the PC";
      if (batteryLow) return "the battery is nearly empty, plug it in";
      return "";
    }, []() -> std::string {
      const uint32_t ip = tailnet && microlink_is_connected(tailnet) ? microlink_get_vpn_ip(tailnet) : 0;
      if (!ip) return "";
      char b[16];
      snprintf(b, sizeof b, "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 8 & 255), (unsigned)(ip & 255));
      return b;
    });
    plat::spawn("tiles", 12288, [] { map.run([] { return wifiUp.load(); }); });
  };
  if (!configured) setNet(NetState::NoConfig);
  bool started = !configured;

  const int ox = (M5.Display.width() - kScreen) / 2, oy = (M5.Display.height() - kScreen) / 2;
  static int16_t audio[512];
  bool talking = false, waiting = false;                // waiting: for the microphone
  bool onGlass = false, onLeft = false, onRight = false, ignore = false;
  bool both = false;                                    // the two side buttons together: neither does what it does alone
  uint32_t bothAt = 0;
  uint32_t pressedAt = 0, rightAt = 0, releasedAt = 0, redAt = 0;
  uint32_t lastStatus = 0;
  static ScreenPower power;
  power.begin(plat::ms());
  static Stopwatch::Save nap;
  const bool napped = takeNap(nap);
  if (napped) keptStopwatch = nap;
  ui.greet(napped);
  ui.wake = [] { power.message(plat::ms()); };
  bool greenOn = true;
  unsigned seen = 0;
  int brightness = -1, shiftX = 0, shiftY = 0;
  bool plugged = false;
  bool slept = ui.stopwatch.restore(keptStopwatch, plat::ms(), epochMs());  // the clock may be a little off after sleeping
  int64_t clockAhead = epochMs() - plat::ms();
  uint32_t newsAt = 0, petSavedAt = 0;
  static Timers::Save keptTimers;
  if (loadTimers(keptTimers)) ui.timers.restore(keptTimers, plat::ms(), epochMs());
  unsigned timersSaved = ui.timers.version();
  slept |= ui.timers.running();
  auto keepTimers = [&timersSaved] {
    if (timersSaved == ui.timers.version()) return;
    timersSaved = ui.timers.version();
    ui.timers.save(keptTimers, plat::ms(), epochMs());
    saveTimers(keptTimers);
  };
  static Alarms::Save keptAlarms;
  if (loadAlarms(keptAlarms)) ui.alarms.restore(keptAlarms);
  unsigned alarmsSaved = ui.alarms.version();
  auto keepAlarms = [&alarmsSaved] {
    if (alarmsSaved == ui.alarms.version()) return;
    alarmsSaved = ui.alarms.version();
    ui.alarms.save(keptAlarms);
    saveAlarms(keptAlarms);
  };
  static Reminder::Save keptReminder;
  if (loadReminder(keptReminder)) ui.reminder.restore(keptReminder);
  ui.row.load(loadPages());
  ui.rowChanged = [] { savePages(ui.row.save()); };
  ui.setDevice(deviceStatus());  // is the clock right?
  const bool timerWoke = esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_TIMER);
  if (const int64_t next = ui.wakeIn(); timerWoke && next > 1000) power.button(plat::ms());  // it is a little early: stay dark until then
  if (const int64_t next = ui.wakeIn(); timerWoke & BIT(ESP_SLEEP_WAKEUP_TIMER) && next > kNoSleepMs * 3 / 2) {
    if (napped) saveNap(&nap);
    deepSleep(next);
  }
  ui.motion = M5.Imu.isEnabled();
  if (Vec3 v; loadLevel(v)) ui.level.setOffset(v);
  if (static Safari::Save s; loadSafari(s)) ui.safari.load(s);
  if (loadScanning()) ui.scanWasCut(), saveScanning(false);
  ui.scanRuns = saveScanning;
  ui.version = std::string(esp_app_get_description()->date, 6) + " " + std::string(esp_app_get_description()->time, 5);
  ui.safariChanged = [] { saveSafari(ui.safari.save()); };
  ui.shakeBefore = loadShake();
  ui.levelSet = [] { saveLevel(ui.level.offset()); };
  ui.shakeKept = [] { saveShake(ui.shakeBefore); };
  input::start({ui.knife, ui.level, ui.shake});
  ui.restart = [&keepTimers, &keepAlarms] {
    if (ui.scanning()) saveScanning(false);
    keepTimers();
    keepAlarms();
    ui.stopwatch.save(keptStopwatch, plat::ms(), epochMs());
    savePet(ui.pet.save());
    firmwareWorks();
    esp_restart();
  };

  for (;;) {
    uint32_t now = plat::ms();
    if (buzzUntil && (int32_t)(now - buzzUntil) >= 0 && M5.Power.setVibration(0)) buzzUntil = 0;  // until the chip says yes
    keepNotes(model);
    auto closeReport = [] {
      std::lock_guard<std::mutex> l(model.mutex);
      model.report.clear();
      model.changed();
    };
    if (!model.report.empty() && now > 60000) closeReport();
    if (!started && model.report.empty()) {
      startNetwork();
      started = true;
    }
    // Everything that happened while the last picture was drawn, in order.
    for (input::Event e; input::next(e);) {
      using input::Event;
      if (e.kind == Event::Red) {
        if (ui.presenting()) continue;  // only a long press on the right button leaves that
        if (talking) {
          talking = false;
          agents.cancelTalk();
        }
        ui.letGo();
        if (ui.due()) ui.hushRinging();
        ui.speakStop(0);
        both = false;
        ui.redPressed();
        power.button(now);
        redAt = now;
        ignore = onGlass || onLeft || onRight;
        continue;
      }
      const bool first = !onGlass && !onLeft && !onRight;
      if (e.kind == Event::Touch) onGlass = e.on;
      if (e.kind == Event::Press) (e.on ? onLeft : onRight) = true;
      if (e.kind == Event::Release) (e.on ? onLeft : onRight) = false;
      const bool none = !onGlass && !onLeft && !onRight;
      // On a dark screen nothing counts, so a sleeve cannot wake the watch or open the garage. Without a red button that can
      // be read there has to be another way to wake it. The press that closes the crash report does nothing else either.
      const bool dark = power.dark();
      if (first && dark && e.kind == Event::Press && !red::answers()) power.message(now);
      if (dark || (first && !model.report.empty())) ignore = !none || dark;
      if (first && !none && redAt && e.ms - redAt < kAfterRedMs) ignore = true;  // the hand that pressed the red button
      if (!dark) power.used(now);
      if (ignore) {
        if (none) {
          ignore = false;
          if (!dark && !model.report.empty() && now > 1500) closeReport();
        }
        continue;
      }
      if (ui.presenting()) {  // here a button counts when it goes down or up, however long that takes
        if (e.kind == Event::Press || e.kind == Event::Release) ui.presentButton(e.on, e.kind == Event::Press, e.ms);
        continue;
      }
      if (e.kind == Event::Press && onLeft && onRight) {
        both = true;
        bothAt = e.ms;
        ui.speakCancel();
        if (talking) {
          talking = false;
          agents.cancelTalk();
        }
      }
      if (both && e.kind != Event::Touch) {
        if (!onLeft && !onRight) both = false;
        continue;
      }
      switch (e.kind) {
        case Event::Touch: ui.touch(e.on, e.x - ox, e.y - oy, e.ms); break;
        case Event::Press:
          (e.on ? pressedAt : rightAt) = e.ms;
          break;
        case Event::Click:
          if (e.on) ui.nextItem(pressedAt);
          else ui.nextPage(e.ms);
          break;
        case Event::Hold:
          if (!e.on) {
            ui.activate(rightAt);
            break;
          }
          ui.talkStart(pressedAt);
          {
            std::lock_guard<std::mutex> l(model.mutex);
            talking = model.talk == Talk::Listening;
            if (talking) {
              recorder::on();  // it is off on the page for the PC
              releasedAt = 0;
              waiting = !recorder::ready();
              model.micReady = !waiting;
              // Many people start to speak while they press, before it counts as holding.
              if (!waiting) recorder::start(plat::ms() - pressedAt + 100);
            }
          }
          break;
        case Event::Release:
          if (e.on && talking && !releasedAt) releasedAt = e.ms;
          if (e.on) ui.speakStop(e.ms);
          break;
        case Event::Red: break;  // see above
      }
    }
    now = plat::ms();
    if (((onGlass || onLeft || onRight) && !ignore) || talking) power.busy(now);
    if (greenOn && now > kLightMs) red::light(greenOn = false);
    if (timeCame.exchange(false)) {  // the clock chip keeps the time while the watch sleeps fully
      const time_t t = time(nullptr);
      tm utc;
      gmtime_r(&t, &utc);
      M5.Rtc.setDateTime(&utc);
    }
    if (ui.due()) power.message(now);  // also on a dark screen
    voiceBoxWork();
    scannerWork();
    ui.holdBoth(both && onLeft && onRight && !ignore ? std::max<int32_t>(now - bothAt, 1) : 0);
    recorder::keepGoing();
    if (talking) {
      if (waiting && recorder::ready()) {
        waiting = false;
        recorder::start(0);
        ui.buzz(25);
        std::lock_guard<std::mutex> l(model.mutex);
        model.micReady = true;
        model.changed();
      }
      while (size_t n = waiting ? 0 : recorder::read(audio, 512)) {
        int64_t sum = 0;
        for (size_t i = 0; i < n; i++) sum += (int64_t)audio[i] * audio[i];
        ui.setMicLevel(std::min(100, (int)(sqrtf(sum / (float)n) / 8)));
        agents.pushAudio(audio, n);
      }
      if (releasedAt && (waiting || now - releasedAt > kTailMs)) {
        talking = false;
        if (recorder::lost()) plat::log("microphone: %u samples lost", (unsigned)recorder::lost());
        if (waiting) agents.cancelTalk();
        else ui.talkStop();
      }
    }

    static bool appOn = false;
    static uint32_t appOnAt = 0;
    if (ui.screen.app && !appOn && now > 8000) appOn = true, appOnAt = now, ui.appWanted(true);  // after a restart
    const auto appState = appRadio().state();
    const bool appStarts = appState == AppRadio::State::Starting && now - appOnAt < 60000;
    ui.serveApp();
    if (static AppLink::Save k; link.takeSave(k)) saveApp(k);

    if (now - lastStatus > 1000) {
      lastStatus = now;
      DeviceStatus d = deviceStatus();
      if (d.plugged != plugged) power.cable(now);
      plugged = d.plugged;
      ui.setDevice(d);
      keyboardBattery(d.battery);
      batteryLow = !d.plugged && d.battery >= 0 && d.battery < 10;
      // The first time from the internet after sleeping shows how far the clock was off, and so the stopwatch.
      const int64_t ahead = epochMs() - plat::ms();
      if (slept && llabs(ahead - clockAhead) > 5) {
        if (clockAhead > 1700000000000) ui.stopwatch.correct(ahead - clockAhead), ui.timers.correct(ahead - clockAhead);
        slept = false;
      }
      if (llabs(ahead - clockAhead) > 1000) ui.timers.touch();  // what is kept goes by the time of day
      if (llabs(ahead - clockAhead) > 600000) ui.alarms.replan();
      clockAhead = ahead;
      ui.stopwatch.save(keptStopwatch, now, epochMs());
      if (ui.pet.wantsSave() && (!petSavedAt || now - petSavedAt > kPetSaveMs)) {
        petSavedAt = now;
        savePet(ui.pet.save());
      }
    }
    bool busy, news;
    {
      std::lock_guard<std::mutex> l(model.mutex);
      busy = model.talk == Talk::Listening || model.talk == Talk::Reading || model.net == NetState::NeedsLogin || model.net == NetState::NoConfig;
      news = model.version != seen;
      seen = model.version;
    }
    if (busy) power.busy(now);
    const ScreenPower::Now state = {now, ui.screen.level, plugged, ui.screen.onPlugged, ui.screen.onBattery,
                                    ui.timing(), ui.sharpening() || ui.measuring(), ui.presenting(), ui.scanning() || netScan.busy() || link.linked(), ui.screen.awake};
    const int want = power.brightness(state);
    if (want != brightness) {
      M5.Display.setBrightness(want);
      if (!want != !brightness || brightness < 0) {
        if (!want) ui.closeSettings();
        ui.sensors(want);
        input::calm(!want);
      }
      brightness = want;
    }
    // Not on the page for the PC, because Bluetooth needs the memory of the microphone. Holding the left button there still works,
    // only it takes a second before the watch hears anything.
    if (config.hasHermes() || config.hasBridge()) {
      static bool hears = false;
      if (const bool hear = want && ((!ui.forPc() && !ui.scanning() && !ui.updating() && !appStarts) || talking) && !voiceBoxSpeaking(); hear != hears) {
        hears = hear;
        if (hear) recorder::on();
        else recorder::off();
      }
    }
    ui.setSleepy(want && power.dimmed(state));
    keepTimers();
    keepAlarms();
    if (const int64_t next = ui.wakeIn(); power.sleeps(state) && !timerSoon(next)) {
      ui.stopwatch.save(keptStopwatch, plat::ms(), epochMs());
      saveNap(&keptStopwatch);
      savePet(ui.pet.save());
      ui.keepReminder(keptReminder);
      saveReminder(keptReminder);
      deepSleep(next);
    }

    joinWifi(plat::ms());
    {
      static uint32_t onlineAt = 0, updatedAt = 0;
      static bool works = false;
      if (!online) onlineAt = 0;
      else if (!onlineAt) onlineAt = now;
      if (!works && (now > kTrialMs || (onlineAt && now - onlineAt > kTrialOnlineMs))) works = true, firmwareWorks();
      if (ui.updating()) {
        power.message(now);
        power.busy(now);
      }
      if (updater().phase() != Updater::Phase::Restarting) updatedAt = 0;
      else if (!updatedAt) updatedAt = now;
      else if (now - updatedAt > 1500) ui.restart();
    }
    input::secret(ui.typing());

    if (keyboardStuck()) keyboardGiveUp();  // the page says so. The rest of the watch goes on
    static uint32_t netTriedAt = 0;
    static bool wifiLooks = false;  // it runs without a connection
    if (!netPaused && (ui.scanning() || ((ui.forPc() || appStarts) && keyboardNeedsRoom()))) netScan.stop(), pauseNet(true), wifiLooks = false;
    if (!ui.scanning()) wifiLooks = false;
    // Bluetooth goes first, because it needs the most memory in one piece.
    if (netPaused && ui.scanning() && !wifiLooks && bluetoothListening() == ScanState::On) {
      wifiLooks = true;
      if (esp_err_t e = esp_wifi_start(); e != ESP_OK) input::note("scan-nowifi", e, 0);
    } else if (netPaused && !ui.forPc() && !ui.scanning() && !appStarts && now - netTriedAt > 2000) netTriedAt = now, pauseNet(false);
    keyboardMayStart(online || netPaused || now > 30000);

    // With the screen off only news is looked at: a question from an agent switches the screen on.
    const uint32_t drawAt = plat::ms();
    if (news) newsAt = now;
    if ((brightness || now - newsAt < 200) && ui.update()) {
      const uint32_t pushAt = plat::ms();
      static constexpr int8_t path[][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
      int step = power.stays(state) && power.idle(now) > ScreenPower::kCalmAfterMs ? power.idle(now) / kShiftEveryMs % std::size(path) : 0;
      int sx = path[step][0] * kShift, sy = path[step][1] * kShift;
      if (sx != shiftX || sy != shiftY) M5.Display.fillScreen(TFT_BLACK);
      shiftX = sx, shiftY = sy;
      ui.canvas().pushSprite(&M5.Display, ox + sx, oy + sy);
      ui.showApp();
      if (power.idle(pushAt) < 1500) input::note("frame", pushAt - drawAt, plat::ms() - pushAt);  // for the log of touches
    }
    if (!brightness) ui.inTheDark();
    plat::sleepMs(brightness ? 5 : 40);
  }
}
