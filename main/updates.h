#pragma once
#include <string>

#include "updater.h"
// New firmware over Wi-Fi: where it is written, and going back to the old one when the new one does not start.
Updater& updater();
void startUpdates(std::function<bool()> up, std::function<std::string()> busy, std::function<std::string()> tailnetAddress);
// Right after an update the bootloader goes back to the old firmware at the next start, unless this was called. So it is called
// once this firmware has proved to work, and before every restart or full sleep that is on purpose.
void firmwareWorks();
enum class UpdateResult { None, Updated, WentBack };
UpdateResult updateResult();      // once, at the start
void setUpdateKey(const Updater::Key& k);  // arrived over USB
