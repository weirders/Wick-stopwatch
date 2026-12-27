#include "usb_drive.h"

#include <M5Unified.h>
#include <esp_attr.h>
#include <esp_mac.h>
#include <esp_private/usb_phy.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>
#include <time.h>
#include <tusb.h>

#include <atomic>

#include "avatar.h"
#include "gfx.h"
#include "platform.h"
#include "scanner.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/usb_serial_jtag_reg.h"
#include "theme.h"

static constexpr uint32_t kMagic = 0x57494B55;
static constexpr uint32_t kLongestMs = 30 * 60 * 1000;
RTC_NOINIT_ATTR static uint32_t asked;  // survives a restart, not a loss of power

static LogDrive* drive;
static std::atomic<bool> ejected{false};
static std::atomic<uint32_t> readAt{0};

void nextStartIsUsbDrive() { asked = kMagic; }

// The switch between the two is in the part of the chip that a restart does not touch.
static void givePlugBack() {
  CLEAR_PERI_REG_MASK(RTC_CNTL_USB_CONF_REG, RTC_CNTL_SW_HW_USB_PHY_SEL | RTC_CNTL_SW_USB_PHY_SEL | RTC_CNTL_USB_PAD_ENABLE);
  CLEAR_PERI_REG_MASK(USB_SERIAL_JTAG_CONF0_REG, USB_SERIAL_JTAG_PHY_SEL | USB_SERIAL_JTAG_PAD_PULL_OVERRIDE | USB_SERIAL_JTAG_DP_PULLUP |
                                                     USB_SERIAL_JTAG_DP_PULLDOWN | USB_SERIAL_JTAG_DM_PULLUP | USB_SERIAL_JTAG_DM_PULLDOWN);
  CLEAR_PERI_REG_MASK(USB_SERIAL_JTAG_CONF0_REG, USB_SERIAL_JTAG_USB_PAD_ENABLE);  // so the computer sees that something changed
  vTaskDelay(pdMS_TO_TICKS(50));
  SET_PERI_REG_MASK(USB_SERIAL_JTAG_CONF0_REG, USB_SERIAL_JTAG_DP_PULLUP);
  SET_PERI_REG_MASK(USB_SERIAL_JTAG_CONF0_REG, USB_SERIAL_JTAG_USB_PAD_ENABLE);
}

bool usbDriveAsked() {
  const bool yes = asked == kMagic && esp_reset_reason() == ESP_RST_SW;
  asked = 0;
  if (!yes && GET_PERI_REG_MASK(RTC_CNTL_USB_CONF_REG, RTC_CNTL_SW_HW_USB_PHY_SEL)) givePlugBack();
  return yes;
}

[[noreturn]] static void leave() {
  tud_disconnect();
  vTaskDelay(pdMS_TO_TICKS(100));
  givePlugBack();
  esp_restart();
}

// ---- What TinyUSB asks -----------------------------------------------------------------------

static const tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t), .bDescriptorType = TUSB_DESC_DEVICE, .bcdUSB = 0x0200,
    .bDeviceClass = 0, .bDeviceSubClass = 0, .bDeviceProtocol = 0, .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x303A, .idProduct = 0x4002, .bcdDevice = 0x0100,  // Espressif's number for a TinyUSB drive
    .iManufacturer = 1, .iProduct = 2, .iSerialNumber = 3, .bNumConfigurations = 1};
static const uint8_t configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUD_CONFIG_DESC_LEN + TUD_MSC_DESC_LEN, 0, 250),
    TUD_MSC_DESCRIPTOR(0, 0, 0x01, 0x81, 64)};

extern "C" {
uint8_t const* tud_descriptor_device_cb(void) { return (const uint8_t*)&device; }
uint8_t const* tud_descriptor_configuration_cb(uint8_t) { return configuration; }
uint16_t const* tud_descriptor_string_cb(uint8_t index, uint16_t) {
  static uint16_t out[33];
  char serial[13];
  uint8_t mac[6] = {};
  esp_efuse_mac_get_default(mac);
  snprintf(serial, sizeof serial, "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  const char* s = index == 1 ? "M5Stack" : index == 2 ? "Wick StopWatch log" : index == 3 ? serial : nullptr;
  size_t n = 0;
  if (index == 0) out[++n] = 0x0409;
  else if (!s) return nullptr;
  else for (; s[n] && n < 32; n++) out[n + 1] = s[n];
  out[0] = TUSB_DESC_STRING << 8 | (2 * n + 2);
  return out;
}
void tud_msc_inquiry_cb(uint8_t, uint8_t vendor[8], uint8_t product[16], uint8_t revision[4]) {
  memcpy(vendor, "M5Stack ", 8), memcpy(product, "Wick log        ", 16), memcpy(revision, "1.0 ", 4);
}
bool tud_msc_test_unit_ready_cb(uint8_t lun) {
  if (ejected) tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);  // no medium
  return !ejected;
}
void tud_msc_capacity_cb(uint8_t, uint32_t* count, uint16_t* size) { *count = LogDrive::kBlocks, *size = LogDrive::kBlock; }
bool tud_msc_start_stop_cb(uint8_t, uint8_t, bool start, bool eject) {
  if (eject && !start) ejected = true;
  return true;
}
bool tud_msc_is_writable_cb(uint8_t) { return false; }
int32_t tud_msc_read10_cb(uint8_t, uint32_t block, uint32_t offset, void* to, uint32_t size) {
  if (offset || block >= LogDrive::kBlocks) return -1;
  const uint32_t n = size / LogDrive::kBlock;
  for (uint32_t i = 0; i < n; i++) drive->block(block + i, (uint8_t*)to + i * LogDrive::kBlock);
  readAt = plat::ms();
  return n * LogDrive::kBlock;
}
int32_t tud_msc_write10_cb(uint8_t, uint32_t, uint32_t, uint8_t*, uint32_t) { return -1; }
int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const[16], void*, uint16_t) {
  tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);  // not known here
  return -1;
}
}

// ---- The mode --------------------------------------------------------------------------------

static void draw(M5Canvas& c, Clip clip, const char* head, const char* line, const char* more) {
  c.fillScreen(TFT_BLACK);
  drawClip(c, kScreen / 2, 160, 210, clip, plat::ms());
  c.setTextDatum(middle_center);
  auto put = [&](const char* s, int y, const lgfx::IFont* font, uint32_t color) {
    c.setFont(font);
    c.setTextColor(lgfx::color888(color >> 16, color >> 8 & 255, color & 255));
    c.drawString(s, kScreen / 2, y);
  };
  put(head, 292, &fonts::FreeSansBold18pt7b, theme::text);
  put(line, 334, &fonts::FreeSans12pt7b, theme::accent);
  put(more, 372, &fonts::FreeSans9pt7b, theme::dim);
  c.pushSprite(&M5.Display, (M5.Display.width() - kScreen) / 2, (M5.Display.height() - kScreen) / 2);
}

void usbDrive() {
  static M5Canvas c;
  c.setPsram(true);
  c.setColorDepth(16);
  if (!c.createSprite(kScreen, kScreen)) leave();
  M5.Display.setBrightness(150);
  draw(c, Clip::Waiting, "USB drive", "Reading the log", "one moment");
  withLog([](SpotLog& log) {
    const size_t size = log.prepare();
    drive = new LogDrive(size, time(nullptr), [&log](size_t at, char* to, size_t n) { return log.readCsv(at, to, n); });
  });
  if (!drive) leave();
  usb_phy_config_t phy = {};
  phy.controller = USB_PHY_CTRL_OTG, phy.target = USB_PHY_TARGET_INT, phy.otg_mode = USB_OTG_MODE_DEVICE, phy.otg_speed = USB_PHY_SPEED_FULL;
  usb_phy_handle_t handle;
  const tusb_rhport_init_t port = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
  if (usb_new_phy(&phy, &handle) != ESP_OK || !tusb_rhport_init(0, &port)) leave();
  // The log is read from the flash, so its stack has to be in internal memory.
  xTaskCreate([](void*) { for (;;) tud_task(); }, "usb", 6144, nullptr, 5, nullptr);
  const uint32_t from = plat::ms();
  while (plat::ms() - std::max<uint32_t>(from, readAt) < kLongestMs && !ejected) {
    M5.update();
    if (plat::ms() - from > 1000 && (M5.BtnA.wasPressed() || M5.BtnB.wasPressed())) break;
    draw(c, tud_mounted() ? Clip::Done : Clip::Waiting, "USB drive", tud_mounted() ? "WICK-LOG.CSV is on it" : "Connect me to your PC", "Press a side button to stop");
    vTaskDelay(pdMS_TO_TICKS(40));
  }
  vTaskDelay(pdMS_TO_TICKS(300));  // the answer to "eject"
  leave();
}
