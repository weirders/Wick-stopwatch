#pragma once
#include "alarms.h"
#include "app_link.h"
#include "config.h"
#include "knife.h"
#include "safari.h"
#include "pet.h"
#include "reminder.h"
#include "sound.h"
#include "stopwatch.h"
#include "timers.h"
#include "updater.h"
#include "wifi_joiner.h"
#include <functional>
#include <memory>
// Settings live in flash (NVS) and arrive over USB from setup.py, so no secret is ever in the firmware file.
bool loadSettings(Config& c);
struct ScreenSettings;
void loadScreen(ScreenSettings& s);        // the switches in the settings panel
void saveNap(const Stopwatch::Save* s);     // before full sleep, because waking with the red button clears the other memory
bool takeNap(Stopwatch::Save& s);          // true once after full sleep
void saveScreen(const ScreenSettings& s);  // writes to flash: only from a task with its stack in internal memory
bool loadTimers(Timers::Save& s);
void saveTimers(const Timers::Save& s);
bool loadApp(AppLink::Save& s);      // the browsers that may connect
void saveApp(const AppLink::Save& s);
bool loadAlarms(Alarms::Save& s);
void saveAlarms(const Alarms::Save& s);
bool loadReminder(Reminder::Save& s);  // written before full sleep
void saveReminder(const Reminder::Save& s);
std::string loadPages();             // their order, see PageRow
void savePages(const std::string& s);
bool loadWifi(WifiJoiner::Save& s);  // the networks that were added on the watch
void saveWifi(const WifiJoiner::Save& s);
bool loadPet(PetSave& s);
void savePet(const PetSave& s);
bool loadScanning();                 // the watch restarted in the middle of a scan
void saveScanning(bool on);
bool loadSafari(Safari::Save& s);
void saveSafari(const Safari::Save& s);
bool loadLevel(Vec3& v);             // how far off the motion sensor is
void saveLevel(const Vec3& v);
float loadShake();                   // the shaking that was kept to compare with, mm/s. 0: none
void saveShake(float v);
bool loadUpdateKey(Updater::Key& k);
void saveUpdateKey(const Updater::Key& k);
int loadUpdateTarget();              // the partition that an update went to, until it proved to work. -1: none
void saveUpdateTarget(int subtype);
using TouchLog = std::function<void(const std::function<bool(const char* line)>& out)>;
void startSettingsPort(std::function<std::shared_ptr<const Sound>()> lastSound, TouchLog touches);  // listens on USB; restarts the watch after new settings
