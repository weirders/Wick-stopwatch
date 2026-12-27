#include "updates.h"

#include <esp_app_desc.h>
#include <esp_ota_ops.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <string.h>

#include "platform.h"
#include "settings.h"

Updater& updater() {
  static Updater u;
  return u;
}

// Writing to flash needs a stack in internal memory, and that is scarce. So there is a task for it only while it is needed.
static struct : Updater::Store {
  enum Job { Begin, Write, Finish, Abort };
  SemaphoreHandle_t todo = xSemaphoreCreateBinary(), done = xSemaphoreCreateBinary();
  Job job = Begin;
  const uint8_t* data = nullptr;
  size_t size = 0;
  esp_err_t result = ESP_OK;
  esp_ota_handle_t handle = 0;
  const esp_partition_t* to = nullptr;

  void work() {
    for (bool on = true; on;) {
      xSemaphoreTake(todo, portMAX_DELAY);
      switch (job) {
        case Begin:
          firmwareWorks();  // it does, and otherwise there is no place for another one
          to = esp_ota_get_next_update_partition(nullptr);
          result = !to ? ESP_ERR_NOT_FOUND : size > to->size ? ESP_ERR_INVALID_SIZE : esp_ota_begin(to, OTA_WITH_SEQUENTIAL_WRITES, &handle);
          on = result == ESP_OK;
          break;
        case Write:
          result = esp_ota_write(handle, data, size);
          break;
        case Finish:
          result = esp_ota_end(handle);  // checks the whole image
          if (result == ESP_OK) {
            esp_app_desc_t d;
            result = esp_ota_get_partition_description(to, &d);
            if (result == ESP_OK && strcmp(d.project_name, esp_app_get_description()->project_name)) result = ESP_ERR_NOT_SUPPORTED;
          }
          if (result == ESP_OK) result = esp_ota_set_boot_partition(to);
          if (result == ESP_OK) saveUpdateTarget(to->subtype);
          on = false;
          break;
        case Abort:
          result = esp_ota_abort(handle);
          on = false;
          break;
      }
      xSemaphoreGive(done);
    }
    vTaskDelete(nullptr);
  }

  bool run(Job j, std::string& why) {
    job = j;
    xSemaphoreGive(todo);
    xSemaphoreTake(done, portMAX_DELAY);
    if (result == ESP_OK) return true;
    plat::log("update: step %d failed, %s", j, esp_err_to_name(result));
    why = result == ESP_ERR_OTA_VALIDATE_FAILED || result == ESP_ERR_NOT_SUPPORTED ? "that is no firmware for this watch"
          : result == ESP_ERR_INVALID_SIZE                                         ? "it is too big"
                                                                                   : "the flash said " + std::string(esp_err_to_name(result));
    return false;
  }

  bool begin(size_t n, std::string& why) override {
    size = n;
    if (xTaskCreate([](void* p) { ((decltype(this))p)->work(); }, "update", 4096, this, 5, nullptr) != pdPASS) return why = "not enough memory", false;
    if (!run(Begin, why)) return false;
    esp_wifi_set_ps(WIFI_PS_NONE);  // faster
    return true;
  }
  bool write(const uint8_t* d, size_t n, std::string& why) override {
    data = d, size = n;
    return run(Write, why);
  }
  bool finish(std::string& why) override {
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    return run(Finish, why);
  }
  void abort() override {
    std::string why;
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    run(Abort, why);
  }
} store;

void startUpdates(std::function<bool()> up, std::function<std::string()> busy, std::function<std::string()> tailnetAddress) {
  if (Updater::Key k; loadUpdateKey(k)) updater().setKey(k);
  static Updater::Machine m;
  static const char* digits = "0123456789abcdef";
  for (int i = 0; i < 8; i++) {
    const uint8_t v = esp_app_get_description()->app_elf_sha256[i];
    m.build += digits[v >> 4], m.build += digits[v & 15];
  }
  m.busy = std::move(busy);
  m.tailnetAddress = std::move(tailnetAddress);
  m.known = [] {};
  plat::spawn("updates", 6144, [up = std::move(up)] { updater().run(up, store, m); });
}

void setUpdateKey(const Updater::Key& k) {
  saveUpdateKey(k);
  updater().setKey(k);
}

static bool onTrial() {
  esp_ota_img_states_t s;
  const esp_partition_t* p = esp_ota_get_running_partition();
  return p && esp_ota_get_state_partition(p, &s) == ESP_OK && s == ESP_OTA_IMG_PENDING_VERIFY;
}

void firmwareWorks() {
  if (!onTrial()) return;
  const esp_err_t e = esp_ota_mark_app_valid_cancel_rollback();
  plat::log("update: this firmware works, so it stays (%d)", e);
  saveUpdateTarget(-1);
}

UpdateResult updateResult() {
  const int target = loadUpdateTarget();
  if (target < 0) return UpdateResult::None;
  if (esp_ota_get_running_partition()->subtype == target) {
    if (!onTrial()) saveUpdateTarget(-1);
    return UpdateResult::Updated;
  }
  saveUpdateTarget(-1);
  return UpdateResult::WentBack;
}
