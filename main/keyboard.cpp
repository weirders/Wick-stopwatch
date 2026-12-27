#include "keyboard.h"

#include <esp_bt.h>
#include <esp_heap_caps.h>
#include <esp_hidd.h>
#include <esp_mac.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <host/ble_att.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>
#include <host/ble_store.h>
#include <host/util/util.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <nvs.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>

#include "input.h"
#include "platform.h"

extern "C" void ble_store_config_init(void);  // has no header of its own

static constexpr char kName[] = "Wick StopWatch";
static constexpr uint32_t kPairMs = 120000, kSecureMs = 20000;
static constexpr size_t kRoom = 60 * 1024, kPiece = 20 * 1024;  // internal memory that has to be free before Bluetooth starts
static constexpr int kKeysId = 1, kMediaId = 2;
static constexpr int kDownMs = 25;
static constexpr uint32_t kAskMs = 5000;     // so often the radio has to show that it still answers
static constexpr uint32_t kFreshMs = 60000;
static constexpr int kWaitS = 20;            // so long it waits for its turn and for memory
static constexpr int kShareS = 3;            // after this it asks for Wi-Fi to stop, see keyboardNeedsRoom()
static constexpr int kTries = 10;            // to start the task of this file, see want()
static constexpr uint32_t kStuckMs = 15000;  // longer than a slow start and a few commands that time out after 2 s

static const uint8_t reportMap[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, kKeysId,                          // a keyboard
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,                 // ctrl, shift, alt, windows: a bit each
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x75, 0x08, 0x95, 0x01, 0x81, 0x01,                                         // one byte that means nothing
    0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x75, 0x01, 0x95, 0x05, 0x91, 0x02,     // lamps such as caps lock, not used
    0x75, 0x03, 0x95, 0x01, 0x91, 0x01,
    0x05, 0x07, 0x19, 0x00, 0x29, 0x73, 0x15, 0x00, 0x25, 0x73,                 // six keys at once
    0x75, 0x08, 0x95, 0x06, 0x81, 0x00, 0xC0,
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, kMediaId,                         // media keys
    0x19, 0x00, 0x2A, 0xFF, 0x03, 0x15, 0x00, 0x26, 0xFF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0};

struct Job {
  enum Kind : uint8_t { Want, Scan, App, Pair, Press, Media } kind;
  bool on = false;
  KeyPress key = {};
  uint16_t usage = 0;
};

static QueueHandle_t jobs;
static std::atomic<PcState> shown{PcState::Off};
// These belong to the task of this file, except where the host task of NimBLE sets them.
static std::atomic<bool> synced{false}, secure{false}, stranger{false};
static std::atomic<uint16_t> conn{BLE_HS_CONN_HANDLE_NONE};
static std::atomic<uint32_t> linkAt{0};
static std::atomic<bool> pairing{false}, simple{false}, again{false};  // simple: the computer asked for the boot keyboard,
// as a BIOS does. again: a known computer had forgotten the watch and pairs once more
static bool started = false, wanted = false;
static bool scanning = false;            // listen to everything nearby, whenever the PC is not wanted
static std::atomic<ScanState> scanShown{ScanState::Off};
static BluetoothHeard scanHeard;
static uint32_t pairAt = 0;
static std::atomic<uint32_t> wellAt{0};  // when Bluetooth last did what it was asked, 0: it is not wanted
static ble_addr_t refused;               // the computer that "Other PC?" let go, so it does not come back in place of the new one
static std::atomic<bool> refuse{false}, leaving{false}, may{false}, needsRoom{false};
static uint8_t addressType;
static std::atomic<int> battery{-1};  // per cent, -1: not known
static std::atomic<uint32_t> tellAt{0};  // when to send that to the computer again, 0: no need
static constexpr uint8_t kOffer = 3;     // goes up when the list of what the watch offers to a computer changes
static esp_hidd_dev_t* hid = nullptr;
static char trouble[48] = "";  // written before the state becomes Failed

// The web app. It gets another address than the keyboard, so a computer that knows the keyboard does not jump at it.
static bool appWanted = false, appShows = false;  // appShows: the advertisement is that of the web app
static std::atomic<AppRadio::State> appShown{AppRadio::State::Off};
static std::atomic<uint16_t> appConn{BLE_HS_CONN_HANDLE_NONE};
static std::atomic<bool> appHears{false};
static std::atomic<AppLink*> appLink{nullptr};
static uint16_t appValue;

static int knownPcs(ble_addr_t* out, int room) {
  int n = 0;
  return ble_store_util_bonded_peers(out, &n, room) == 0 ? n : 0;
}

// The computers that were let in before this connection.
static ble_addr_t known[CONFIG_BT_NIMBLE_MAX_BONDS];
static int knownCount = 0;

// ---- Called by NimBLE ------------------------------------------------------------------------

static int onGap(ble_gap_event* e, void*) {
  ble_gap_conn_desc d;
  switch (e->type) {
    case BLE_GAP_EVENT_CONNECT:
      input::note("pc-in", e->connect.status, e->connect.conn_handle);
      if (e->connect.status) return 0;
      knownCount = knownPcs(known, std::size(known));
      secure = stranger = simple = again = false;
      linkAt = plat::ms();
      conn = e->connect.conn_handle;
      ble_gap_security_initiate(e->connect.conn_handle);
      return 0;
    case BLE_GAP_EVENT_DISCONNECT:
      plat::log("keyboard: disconnected, reason %d", e->disconnect.reason);
      input::note("pc-out", e->disconnect.reason, secure);
      if (stranger) ble_store_util_delete_peer(&e->disconnect.conn.peer_id_addr);
      secure = stranger = false;
      conn = BLE_HS_CONN_HANDLE_NONE;
      return 0;
    case BLE_GAP_EVENT_ENC_CHANGE: {
      input::note("pc-key", e->enc_change.status, pairing);
      if (e->enc_change.status || ble_gap_conn_find(e->enc_change.conn_handle, &d)) {
        plat::log("keyboard: not secured, %d", e->enc_change.status);
        ble_gap_terminate(e->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        return 0;
      }
      const bool old = std::any_of(known, known + knownCount, [&](const ble_addr_t& a) { return !ble_addr_cmp(&a, &d.peer_id_addr); });
      // Without this anybody in the room could take the place of your computer.
      if (!old && !pairing) {
        plat::log("keyboard: an unknown computer was sent away");
        stranger = true;
        ble_gap_terminate(e->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        return 0;
      }
      if (old && pairing && refuse && !again && !ble_addr_cmp(&refused, &d.peer_id_addr)) {
        ble_gap_terminate(e->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        return 0;
      }
      plat::log("keyboard: connected, %s", old ? "known" : "new");
      secure = true;
      tellAt = std::max<uint32_t>(plat::ms() + 3000, 1);
      pairing = false;
      return 0;
    }
    case BLE_GAP_EVENT_SUBSCRIBE:  // it wants to hear about something, maybe about the battery
      input::note("pc-sub", e->subscribe.attr_handle, e->subscribe.cur_notify);
      tellAt = std::max<uint32_t>(plat::ms() + 500, 1);
      return 0;
    case BLE_GAP_EVENT_REPEAT_PAIRING:  // the computer forgot the watch
      if (!pairing || ble_gap_conn_find(e->repeat_pairing.conn_handle, &d)) return BLE_GAP_REPEAT_PAIRING_IGNORE;
      ble_store_util_delete_peer(&d.peer_id_addr);
      again = true;
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    default: return 0;
  }
}

static void appGone() {
  appConn = BLE_HS_CONN_HANDLE_NONE;
  appHears = false;
  if (AppLink* l = appLink) l->closed();
}

static int onAppGap(ble_gap_event* e, void*) {
  switch (e->type) {
    case BLE_GAP_EVENT_CONNECT: {
      input::note("app-in", e->connect.status, e->connect.conn_handle);
      if (e->connect.status) return 0;
      appHears = false;
      appConn = e->connect.conn_handle;
      ble_gap_upd_params p = {};
      p.itvl_min = BLE_GAP_CONN_ITVL_MS(15), p.itvl_max = BLE_GAP_CONN_ITVL_MS(30);
      p.supervision_timeout = BLE_GAP_SUPERVISION_TIMEOUT_MS(4000);
      ble_gap_update_params(e->connect.conn_handle, &p);
      ble_gap_set_data_len(e->connect.conn_handle, 251, 2120);
      return 0;
    }
    case BLE_GAP_EVENT_DISCONNECT:
      input::note("app-out", e->disconnect.reason, 0);
      appGone();
      return 0;
    case BLE_GAP_EVENT_SUBSCRIBE:
      if (e->subscribe.attr_handle != appValue) return 0;
      input::note("app-sub", e->subscribe.cur_notify, ble_att_mtu(e->subscribe.conn_handle));
      if (e->subscribe.cur_notify && !appHears)
        if (AppLink* l = appLink) l->opened();
      appHears = e->subscribe.cur_notify;
      return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:  // this way nobody becomes a computer that may use the keyboard
      if (ble_gap_conn_desc d; !e->enc_change.status && !ble_gap_conn_find(e->enc_change.conn_handle, &d)) ble_store_util_delete_peer(&d.peer_id_addr);
      ble_gap_terminate(e->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
      return 0;
    default: return 0;
  }
}

static int onAppWrite(uint16_t handle, uint16_t, ble_gatt_access_ctxt* c, void*) {
  if (c->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
  uint8_t b[512];
  uint16_t n = 0;
  if (ble_hs_mbuf_to_flat(c->om, b, sizeof b, &n)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
  AppLink* l = appLink;
  if (l && handle == appConn && appHears) l->feed(b, n);
  return 0;
}

// 7769636b-0001-4f1a-9a51-6d3573746f70: what the app writes to, and 0002 what it hears from. 0000 is the service.
#define APP_UUID(n) BLE_UUID128_INIT(0x70, 0x6f, 0x74, 0x73, 0x35, 0x6d, 0x51, 0x9a, 0x1a, 0x4f, n, 0x00, 0x6b, 0x63, 0x69, 0x77)
static const ble_uuid128_t appService = APP_UUID(0), appIn = APP_UUID(1), appOut = APP_UUID(2);

static bool addAppService() {
  static ble_gatt_chr_def parts[3] = {};
  static ble_gatt_svc_def services[2] = {};
  parts[0].uuid = &appIn.u, parts[0].access_cb = onAppWrite, parts[0].flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP;
  parts[1].uuid = &appOut.u, parts[1].access_cb = onAppWrite, parts[1].flags = BLE_GATT_CHR_F_NOTIFY, parts[1].val_handle = &appValue;
  services[0].type = BLE_GATT_SVC_TYPE_PRIMARY, services[0].uuid = &appService.u, services[0].characteristics = parts;
  return !ble_gatts_count_cfg(services) && !ble_gatts_add_svcs(services);
}

static void onSync() {
  if (!ble_hs_util_ensure_addr(0) && !ble_hs_id_infer_auto(0, &addressType)) synced = true;
}

static void onHid(void*, esp_event_base_t, int32_t id, void* data) {
  if (id == ESP_HIDD_PROTOCOL_MODE_EVENT) simple = ((esp_hidd_event_data_t*)data)->protocol_mode.protocol_mode == ESP_HID_PROTOCOL_MODE_BOOT;
}

static int onHeard(ble_gap_event* e, void*) {
  if (e->type != BLE_GAP_EVENT_DISC) return 0;
  const ble_gap_disc_desc& d = e->disc;
  uint8_t mac[6];
  std::reverse_copy(d.addr.val, d.addr.val + 6, mac);
  scanHeard(mac, d.addr.type == BLE_ADDR_PUBLIC, d.rssi, d.data, d.length_data);
  return 0;
}

// ---- The task --------------------------------------------------------------------------------

static bool enoughRoom() {
  return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= kRoom && heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= kPiece;
}

static bool start() {
  const size_t room = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const size_t piece = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  plat::log("keyboard: %u bytes of internal memory free, largest piece %u", (unsigned)room, (unsigned)piece);
  snprintf(trouble, sizeof trouble, "Memory: %u KB free, %u in one piece", (unsigned)(room / 1024), (unsigned)(piece / 1024));
  if (room < kRoom || piece < kPiece) return false;
  if (esp_err_t e = nimble_port_init(); e != ESP_OK) {
    plat::log("keyboard: Bluetooth did not start, %d", e);
    snprintf(trouble, sizeof trouble, "Error %d, %u KB free", (int)e, (unsigned)(room / 1024));
    return false;
  }
  ble_hs_cfg.sync_cb = onSync;
  ble_hs_cfg.reset_cb = [](int reason) {
    plat::log("keyboard: Bluetooth starts again, %d", reason);
    input::note("pc-reset", reason, 0);
    synced = secure = false;
    conn = BLE_HS_CONN_HANDLE_NONE;
    appGone();
    appShows = false;
  };
  ble_hs_cfg.store_status_cb = ble_store_util_status_rr;  // when the list is full, the oldest computer goes
  ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_mitm = 0;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_our_key_dist = ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  static esp_hid_raw_report_map_t maps[] = {{reportMap, sizeof reportMap}};
  esp_hid_device_config_t cfg = {};
  cfg.vendor_id = 0x16C0, cfg.product_id = 0x05DF, cfg.version = 0x0100;  // free to use, as in ESP-IDF's example
  cfg.device_name = kName, cfg.manufacturer_name = "M5Stack", cfg.serial_number = "1";
  cfg.report_maps = maps, cfg.report_maps_len = 1;
  if (esp_hidd_dev_init(&cfg, ESP_HID_TRANSPORT_BLE, onHid, &hid) != ESP_OK) {
    plat::log("keyboard: the keyboard service did not start");
    hid = nullptr;
    nimble_port_deinit();
    return false;
  }
  if (!addAppService()) plat::log("keyboard: no service for the web app");  // behind the others, so those keep their numbers
  ble_svc_gap_device_name_set(kName);
  ble_svc_gap_device_appearance_set(ESP_HID_APPEARANCE_KEYBOARD);
  ble_store_config_init();
  nimble_port_freertos_init([](void*) {
    nimble_port_run();
    nimble_port_freertos_deinit();
  });
  plat::log("keyboard: started, %u bytes of internal memory left", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  return true;
}

static int tellName() {
  ble_hs_adv_fields f = {};
  f.name = (const uint8_t*)kName, f.name_len = strlen(kName), f.name_is_complete = 1;
  return ble_gap_adv_rsp_set_fields(&f);
}

static bool advertise() {
  static const ble_uuid16_t service = BLE_UUID16_INIT(0x1812);
  ble_hs_adv_fields f = {};
  f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  f.appearance = ESP_HID_APPEARANCE_KEYBOARD, f.appearance_is_present = 1;
  f.uuids16 = &service, f.num_uuids16 = 1, f.uuids16_is_complete = 1;
  ble_gap_adv_params p = {};
  p.conn_mode = BLE_GAP_CONN_MODE_UND, p.disc_mode = BLE_GAP_DISC_MODE_GEN;
  p.itvl_min = BLE_GAP_ADV_ITVL_MS(30), p.itvl_max = BLE_GAP_ADV_ITVL_MS(50);
  int rc = ble_gap_adv_set_fields(&f);
  if (!rc) rc = tellName();
  if (!rc) rc = ble_gap_adv_start(addressType, nullptr, BLE_HS_FOREVER, &p, onGap, nullptr);
  if (rc) plat::log("keyboard: cannot show itself, %d", rc);
  return !rc;
}

static bool advertiseApp() {
  static constexpr char name[] = "Wick web app";
  uint8_t mac[6];
  if (esp_read_mac(mac, ESP_MAC_BT) != ESP_OK) return false;
  std::reverse(mac, mac + 6);
  for (uint8_t& b : mac) b ^= 0x5A;
  mac[5] |= 0xC0;  // an address that somebody made up, but that stays
  ble_hs_adv_fields f = {}, more = {};
  f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  f.uuids128 = &appService, f.num_uuids128 = 1, f.uuids128_is_complete = 1;
  more.name = (const uint8_t*)name, more.name_len = strlen(name), more.name_is_complete = 1;
  ble_gap_adv_params p = {};
  p.conn_mode = BLE_GAP_CONN_MODE_UND, p.disc_mode = BLE_GAP_DISC_MODE_GEN;
  p.itvl_min = BLE_GAP_ADV_ITVL_MS(150), p.itvl_max = BLE_GAP_ADV_ITVL_MS(200);
  int rc = ble_hs_id_set_rnd(mac);
  if (!rc) rc = ble_gap_adv_set_fields(&f);
  if (!rc) rc = ble_gap_adv_rsp_set_fields(&more);
  if (!rc) rc = ble_gap_adv_start(BLE_OWN_ADDR_RANDOM, nullptr, BLE_HS_FOREVER, &p, onAppGap, nullptr);
  if (rc) input::note("app-adv", rc, 0);
  return !rc;
}

// True when the web app does not stand in the way of the other two.
static bool serveApp(uint32_t now) {
  static uint32_t freshAt = 0;
  using State = AppRadio::State;
  if (!appWanted || wanted || scanning) {
    if (appConn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(appConn, BLE_ERR_REM_USER_CONN_TERM);
    if (appShows && ble_gap_adv_active()) ble_gap_adv_stop();
    appShows = false;
    if (appShown != State::Failed) appShown = appWanted ? State::Waiting : State::Off;
    return appConn == BLE_HS_CONN_HANDLE_NONE;
  }
  if (appConn != BLE_HS_CONN_HANDLE_NONE) {
    appShown = appHears ? State::Connected : State::Waiting;
    return true;
  }
  appShown = State::Waiting;
  if (conn != BLE_HS_CONN_HANDLE_NONE || ble_gap_disc_active()) return true;
  if (ble_gap_adv_active() && (!appShows || now - freshAt >= kFreshMs)) ble_gap_adv_stop();
  if (!ble_gap_adv_active()) appShows = advertiseApp(), freshAt = now;
  return true;
}

static void send(int id, const void* down, size_t n) {
  static const uint8_t up[8] = {};
  // ESP-IDF restarts the watch when it has no room for a report or does not know it. Room runs out when the PC is just out of reach.
  if (!hid || !secure || simple || os_msys_num_free() < 6) return plat::log("keyboard: a key was not sent");
  esp_hidd_dev_input_set(hid, 0, id, (uint8_t*)down, n);
  vTaskDelay(pdMS_TO_TICKS(kDownMs));
  esp_hidd_dev_input_set(hid, 0, id, (uint8_t*)up, n);
}

// True when Bluetooth does what it should. It asks the radio something now and then, because one that stopped answering
// looks the same as a quiet one.
static bool well(uint32_t now) {
  static uint32_t askedAt = 0;
  static bool answered = true;  // the last time
  const uint16_t handle = conn;
  if (handle != BLE_HS_CONN_HANDLE_NONE) {
    if (!secure && now - linkAt > kSecureMs) ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
    if (now - askedAt >= kAskMs) {
      askedAt = now;
      int8_t strength;
      const int rc = ble_gap_conn_rssi(handle, &strength);
      if (rc) input::note("pc-rssi", rc, handle);
      answered = !rc;
    }
    return answered && (secure || now - linkAt <= kSecureMs);
  }
  static uint32_t freshAt = 0;
  if (ble_gap_adv_active() && now - freshAt >= kFreshMs) ble_gap_adv_stop();  // the radio may have lost it
  if (!ble_gap_adv_active()) {
    answered = advertise();
    freshAt = askedAt = now;
  } else if (now - askedAt >= kAskMs) {
    askedAt = now;
    const int rc = tellName();
    if (rc) input::note("pc-name", rc, 0);
    answered = !rc;
  }
  return answered;
}

// A computer remembers what the watch offered when they met. After a change it has to look again, or it does not hear about the
// battery.
static void offerAgain() {
  nvs_handle_t h;
  if (nvs_open("remote", NVS_READWRITE, &h) != ESP_OK) return;
  uint8_t seen = 0;
  nvs_get_u8(h, "offer", &seen);
  if (seen != kOffer) {
    ble_svc_gatt_changed(1, 0xFFFF);
    input::note("pc-offer", seen, kOffer);
    nvs_set_u8(h, "offer", kOffer);
    nvs_commit(h);
  }
  nvs_close(h);
}

// Windows shows the last level it heard, and does not always ask for a new one.
static void tellBattery() {
  static const ble_uuid16_t service = BLE_UUID16_INIT(0x180F), level = BLE_UUID16_INIT(0x2A19);
  uint16_t def, value;
  const int rc = ble_gatts_find_chr(&service.u, &level.u, &def, &value);
  if (!rc) ble_gatts_chr_updated(value);
  input::note("pc-batt", battery, rc);
}

// Starts the radio, for the PC or to listen around. That needs memory, so it waits for its turn.
static void bringUp() {
  for (int i = 0; !(may && enoughRoom()) && i < kWaitS * 10; i++) {
    needsRoom = i >= kShareS * 10;
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  needsRoom = false;
  input::note("pc-start", heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024,
              heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024);
  started = start();
}

// Listens and sends nothing. Half of the time, so Wi-Fi gets its turn on the same radio. Starts again every minute, because
// a radio that stopped listening looks the same as a quiet place.
static void listen(uint32_t now) {
  static uint32_t freshAt = 0;
  static int failed = 0;
  if (!scanning || wanted) {
    if (ble_gap_disc_active()) ble_gap_disc_cancel();
    failed = 0;
    scanShown = scanning ? ScanState::Paused : ScanState::Off;
    return;
  }
  if (conn != BLE_HS_CONN_HANDLE_NONE || appConn != BLE_HS_CONN_HANDLE_NONE || ble_gap_adv_active()) return;  // still busy with letting go of the PC
  if (ble_gap_disc_active() && now - freshAt >= kFreshMs) ble_gap_disc_cancel();
  if (ble_gap_disc_active()) return;
  ble_gap_disc_params p = {};
  p.itvl = BLE_GAP_SCAN_ITVL_MS(100), p.window = BLE_GAP_SCAN_WIN_MS(50);
  p.passive = 1, p.filter_duplicates = 0;
  const int rc = ble_gap_disc(addressType, BLE_HS_FOREVER, &p, onHeard, nullptr);
  freshAt = now;
  if (rc) input::note("scan-ble", rc, ++failed);
  else failed = 0;
  if (failed > 50) snprintf(trouble, sizeof trouble, "Listening failed, error %d", rc);
  scanShown = !failed ? ScanState::On : failed > 50 ? ScanState::Failed : ScanState::Starting;
}

static void run() {
  for (;;) {
    Job j;
    const bool any = xQueueReceive(jobs, &j, pdMS_TO_TICKS(shown == PcState::Off && !scanning && !appWanted ? 1000 : 100)) == pdTRUE;
    if (any) switch (j.kind) {
        case Job::Want:
          if (j.on && !wanted && started) wellAt = std::max<uint32_t>(plat::ms(), 1);
          wanted = j.on;
          if (wanted && !started) {
            shown = PcState::Starting;
            bringUp();
            wellAt = std::max<uint32_t>(plat::ms(), 1);
            if (!started) {
              shown = PcState::Failed;
              wanted = false;
            }
          }
          if (!wanted) pairing = false;
          if (!j.on && !started) shown = PcState::Off;  // but a start that failed has to stay on the page
          break;
        case Job::Scan:
          scanning = j.on;
          if (scanning && !started) {
            scanShown = ScanState::Starting;
            bringUp();
            if (!started) scanning = false, scanShown = ScanState::Failed;
          } else if (!scanning && !started) {
            scanShown = ScanState::Off;
          }
          break;
        case Job::App:
          appWanted = j.on;
          if (appWanted && !started) {
            appShown = AppRadio::State::Starting;
            bringUp();
          }
          appShown = !appWanted ? AppRadio::State::Off : started ? AppRadio::State::Starting : AppRadio::State::Failed;
          if (!started) appWanted = false;
          break;
        case Job::Pair:
          pairing = j.on;
          pairAt = plat::ms();
          if (ble_gap_conn_desc d; j.on) refuse = secure && conn != BLE_HS_CONN_HANDLE_NONE && !ble_gap_conn_find(conn, &d) && (refused = d.peer_id_addr, true);
          if (j.on && conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
          break;
        case Job::Press: {
          const uint8_t report[8] = {j.key.mods, 0, j.key.code};
          send(kKeysId, report, sizeof report);
          break;
        }
        case Job::Media: {
          const uint8_t report[2] = {(uint8_t)j.usage, (uint8_t)(j.usage >> 8)};
          send(kMediaId, report, sizeof report);
          break;
        }
      }
    if (!wanted) wellAt = 0;
    if (!started || leaving) continue;
    if (!synced) {
      if (scanning) scanShown = ScanState::Starting;
      shown = wanted ? PcState::Starting : PcState::Off;
      if (appWanted) appShown = AppRadio::State::Starting;
      continue;
    }
    // Before the first computer comes in, because the Bluetooth library starts with an empty battery.
    static int told = -1;
    if (const int b = battery; b >= 0 && b != told && esp_hidd_dev_battery_set(hid, b) == ESP_OK) told = b;
    const uint32_t now = plat::ms();
    if (const uint32_t t = tellAt; t && secure && (int32_t)(now - t) >= 0) {
      tellAt = 0;
      offerAgain();
      tellBattery();
    }
    static bool first = true;  // no computer knows the watch yet: no need to ask for a new one
    if (first && wanted) {
      first = false;
      ble_addr_t list[CONFIG_BT_NIMBLE_MAX_BONDS];
      if (!knownPcs(list, std::size(list))) pairing = true, pairAt = now;
    }
    if (pairing && now - pairAt > kPairMs) pairing = false;
    if (!wanted && conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    if (!wanted && !appShows && ble_gap_adv_active()) ble_gap_adv_stop();
    const bool free = serveApp(now);
    listen(now);
    if (wanted && free && well(now)) wellAt = std::max<uint32_t>(plat::ms(), 1);
    if (leaving) continue;
    shown = !wanted ? PcState::Off : secure ? PcState::Connected : pairing ? PcState::Pairing : PcState::Looking;
  }
}

static bool put(const Job& j) { return jobs && xQueueSend(jobs, &j, 0) == pdTRUE; }

// Its stack is in internal memory, because Bluetooth keeps the keys of the computers in flash.
static bool taskRuns() {
  static bool running = false;
  if (!jobs) jobs = xQueueCreate(16, sizeof(Job));
  if (jobs && !running) running = xTaskCreate([](void*) { run(); }, "keyboard", 5120, nullptr, 5, nullptr) == pdPASS;
  return running;
}

static struct : PcLink {
  // There can be too little memory for the task at first. The page asks again as long as the state is Off.
  void want(bool on) override {
    if (!on && !jobs) return;
    if (taskRuns()) {
      if (shown == PcState::Failed && !leaving) shown = PcState::Off;
      put({.kind = Job::Want, .on = on});
      return;
    }
    const int room = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024;
    input::note("pc-notask", room, ++tries);
    if (tries < kTries) return;
    snprintf(trouble, sizeof trouble, "Memory: %d KB free", room);
    shown = PcState::Failed;
    tries = 0;
  }
  void pair(bool on) override {
    if (jobs) put({.kind = Job::Pair, .on = on});
  }
  PcState state() const override { return shown; }
  std::string why() const override { return trouble; }
  bool press(KeyPress key) override { return shown == PcState::Connected && secure && put({.kind = Job::Press, .key = key}); }
  bool media(uint16_t usage) override { return shown == PcState::Connected && secure && put({.kind = Job::Media, .usage = usage}); }

 private:
  int tries = 0;
} theKeyboard;

PcLink& keyboard() { return theKeyboard; }

static struct : AppRadio {
  void want(bool on) override {
    if (!on && !jobs) return;
    if (taskRuns() && put({.kind = Job::App, .on = on})) {
      if (on) appShown = State::Starting;
      return;
    }
    snprintf(trouble, sizeof trouble, "Memory: %d KB free", (int)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
    appShown = State::Failed;
  }
  State state() const override { return leaving ? State::Off : appShown.load(); }
  size_t packet() const override {
    const uint16_t c = appConn;
    return c != BLE_HS_CONN_HANDLE_NONE && appHears ? std::min(ble_att_mtu(c) - 3, 244) : 0;
  }
  bool send(const uint8_t* d, size_t n) override {
    const uint16_t c = appConn;
    if (c == BLE_HS_CONN_HANDLE_NONE || os_msys_num_free() < 12) return false;  // the rest is for what comes in, and for the PC
    os_mbuf* m = ble_hs_mbuf_from_flat(d, n);
    return m && !ble_gatts_notify_custom(c, appValue, m);
  }
  void drop() override {
    const uint16_t c = appConn;
    if (c != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(c, BLE_ERR_REM_USER_CONN_TERM);
  }
  std::string why() const override { return trouble; }
} theApp;

AppRadio& appRadio() { return theApp; }
void appRadioFor(AppLink& l) { appLink = &l; }

void bluetoothListen(bool on, BluetoothHeard heard) {
  if (!on && !jobs) return;
  if (on) scanHeard = heard;
  if (taskRuns() && put({.kind = Job::Scan, .on = on})) {
    if (on) scanShown = ScanState::Starting;
    return;
  }
  snprintf(trouble, sizeof trouble, "Memory: %d KB free", (int)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
  scanShown = ScanState::Failed;
}

ScanState bluetoothListening() { return leaving ? ScanState::Failed : scanShown.load(); }
std::string bluetoothTrouble() { return trouble; }

void keyboardGiveUp() {
  leaving = true;
  wellAt = 0;
  snprintf(trouble, sizeof trouble, "Bluetooth does not answer");
  shown = PcState::Failed;
}

void keyboardMayStart(bool yes) { may = yes; }

void keyboardBattery(int percent) { battery = std::clamp(percent, -1, 100); }

bool keyboardNeedsRoom() { return needsRoom; }

bool keyboardStuck() {
  const uint32_t at = wellAt;
  return at && plat::ms() - at > kStuckMs;
}

// In its own task with a limit, because Bluetooth that does not answer would keep the watch from sleeping.
void keyboardSleep() {
  if (!started) return;
  leaving = true;
  static std::atomic<bool> done{false};
  auto stop = [](void*) {
    if (ble_gap_disc_active()) ble_gap_disc_cancel();
    if (conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    if (appConn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(appConn, BLE_ERR_REM_USER_CONN_TERM);
    vTaskDelay(pdMS_TO_TICKS(100));
    nimble_port_stop();
    esp_bt_controller_disable();
    esp_bt_controller_deinit();
    done = true;
    vTaskDelete(nullptr);
  };
  if (xTaskCreate(stop, "keyboard-off", 4096, nullptr, 5, nullptr) != pdPASS) return;
  for (int i = 0; i < 40 && !done; i++) vTaskDelay(pdMS_TO_TICKS(100));
}
