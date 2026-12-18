#include "config.h"
#include "ble_hid.h"

#include "cfg_ble.h"
#include "esp_hid_gap.h"
#include "hid.h"

#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/dis/ble_svc_dis.h"
#include "services/gap/ble_svc_gap.h"

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"

#if ORBI_DEBUGGING
static const char *TAG = "BLE_HID";

#define BLE_I(fmt, ...) ESP_LOGI(TAG, fmt, ##__VA_ARGS__)
#define BLE_W(fmt, ...) ESP_LOGW(TAG, fmt, ##__VA_ARGS__)
#define BLE_E(fmt, ...) ESP_LOGE(TAG, fmt, ##__VA_ARGS__)
#define BLE_V(fmt, ...) ESP_LOGV(TAG, fmt, ##__VA_ARGS__)
#else
#define BLE_I(fmt, ...) do {} while (0)
#define BLE_W(fmt, ...) do {} while (0)
#define BLE_E(fmt, ...) do {} while (0)
#define BLE_V(fmt, ...) do {} while (0)
#endif

extern "C" void ble_store_config_init(void);

extern "C" void HID_onConnectionEncrypted(void) {
    BLE_I("connection encrypted");
    BleHid::onConnEncrypted();
}

// which = 0 -> input report, 1 -> battery level
extern "C" void HID_onSubscribed(int which, int enabled) {
    BleHid::onSubscribed(which == 0 ? BleHid::Cccd::Input : BleHid::Cccd::Battery, enabled != 0);
}

extern "C" int HID_onGapConnect(uint16_t conn_handle) {
    return BleHid::onGapConnect(conn_handle) ? 1 : 0;
}

extern "C" void HID_onGapDisconnect(void) {
    BleHid::onGapDisconnect();
}

extern "C" void HID_onGapEncrypted(uint16_t conn_handle) {
    BleHid::onGapEncrypted(conn_handle);
}

extern "C" void HID_onEncryptionFailed(void) {
    BleHid::onEncryptionFailed();
}

esp_hid_raw_report_map_t BleHid::REPORT_MAPS = {
    hid_report::REPORT_MAP,
    hid_report::REPORT_MAP_SIZE
};

BleHid &BleHid::instance() {
    static BleHid ble;
    return ble;
}

bool BleHid::begin(const UserConfig *cfg) {
    if (_dev != nullptr) {
        // just paused by end(), already initialized tge stack
        _ended = false;
        _adv_suppressed = false;
        esp_hid_ble_gap_adv_start();
        return true;
    }

    esp_err_t err = ESP_OK;

    REPORT_MAPS = { hid_report::REPORT_MAP, hid_report::REPORT_MAP_SIZE };

    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_BT);
    snprintf(_serial_number, sizeof(_serial_number), "%s%02X%02X%02X%02X%02X%02X",
             SERIAL_NUMBER_PREFIX, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    if (_adv_timer == nullptr) {
        esp_timer_create_args_t args = {};
        args.callback = [](void *) { esp_hid_ble_gap_adv_start(); };
        args.arg = nullptr;
        args.dispatch_method = ESP_TIMER_TASK;
        args.name = "adv";
        if (esp_timer_create(&args, &_adv_timer) != ESP_OK) return false;
    }

    _connected = false;
    _conn_encrypted = false;
    _input_subscribed = false;
    _battery_subscribed = false;

    err |= esp_hid_gap_init(HIDD_BLE_MODE); // init protoclo stack
    // the name is user configurable, force termination in case the stored text
    // filled the whole array
    static char device_name[sizeof(UserConfig::hid_device_name) + 1];
    if (cfg != nullptr) {
        memcpy(device_name, cfg->hid_device_name, sizeof(cfg->hid_device_name));
        device_name[sizeof(cfg->hid_device_name)] = '\0';
    } else {
        memcpy(device_name, ADVERTISING_NAME, sizeof(ADVERTISING_NAME));
    }

    err |= esp_hid_ble_gap_adv_init(ESP_HID_APPEARANCE_GENERIC, device_name); // set advertising packet content
    // Just Works: the board has no passkey display and no keypad, so MITM is
    // off. LE Secure Connections stays on, the fuxking Windows needs it for HID.
    ble_hs_cfg.sm_sc      = 1;
    ble_hs_cfg.sm_mitm    = 0;
    ble_hs_cfg.sm_io_cap  = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 1;
    ble_svc_gap_device_name_set(device_name);
    if (err != ESP_OK) return false;

    esp_hid_device_config_t hid_cfg = {};
    hid_cfg.device_name = device_name;
    hid_cfg.manufacturer_name = CFG_MANUFACTURER_NAME;
    hid_cfg.product_id = CFG_PRODUCT_ID;
    hid_cfg.report_maps = &REPORT_MAPS;
    hid_cfg.report_maps_len = 1;
    hid_cfg.serial_number = _serial_number;
    hid_cfg.vendor_id = CFG_VENDOR_ID;
    hid_cfg.version = CFG_HID_PRODUCT_VERSION;

    err = esp_hidd_dev_init(&hid_cfg, ESP_HID_TRANSPORT_BLE, _eventCallback, &_dev); // write GATT database, register all services
    if (err != ESP_OK) return false;

    ble_svc_dis_hardware_revision_set(HW_REVISION);
    err = esp_hidd_dev_battery_set(_dev, _battery);
    if (err != ESP_OK) return false;

    if (!CfgBle::instance().registerService()) BLE_E("cfg service registration failed");
    CfgBle::instance().begin();

    // let the config blob travel in one packet where the host allows it
    ble_att_set_preferred_mtu(244 + 3);

    ble_store_config_init();
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr; // manage pairing data

    nimble_port_freertos_init(_hostTask); // nimble_port_run()
    return true;
}

bool BleHid::end() {
    if (!_dev) return false;

    _ended = true;
    if (_adv_timer != nullptr) esp_timer_stop(_adv_timer);
    ble_gap_adv_stop();
    disconnect();
    return true;
}

bool BleHid::sendReport(const uint8_t *report, uint16_t len) {
    if (!_dev || !_connected || !_input_subscribed) return false;
    return esp_hidd_dev_input_set(_dev, 0, 1, const_cast<uint8_t *>(report), len) == ESP_OK;
}

void BleHid::setBattery(uint8_t percent) {
    if (percent > 100) percent = 100;
    if (percent == _battery) return;

    _battery = percent;
    if (_dev && _connected) esp_hidd_dev_battery_set(_dev, _battery);
}

bool BleHid::_peerIsBonded(const ble_addr_t *addr) const {
    ble_addr_t peers[8];
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, 8) != 0) return false;
    for (int i = 0; i < count; i++) {
        if (memcmp(&peers[i], addr, sizeof(ble_addr_t)) == 0) return true;
    }
    return false;
}

void BleHid::clearAllBonds() {
    ble_addr_t peers[8];
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, 8) == 0) {
        for (int i = 0; i < count; i++) ble_store_util_delete_peer(&peers[i]);
    }

    _refused_peer = false;
    BLE_I("cleared %d bond(s)", count);

    _adv_suppressed = true;
    if (_adv_timer != nullptr) esp_timer_stop(_adv_timer);
    ble_gap_adv_stop();

    disconnect();
}

void BleHid::onEncryptionFailed() {
    BleHid &self = instance();
    ble_store_util_delete_peer(&self._last_peer);
    BLE_W("encryption failed, dropped the old bond");
}

void BleHid::_deleteOtherBonds(const ble_addr_t *bond_to_keep) const {
    ble_addr_t peers[8];
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, 8) != 0) return;
    for (int i = 0; i < count; i++) {
        if (memcmp(&peers[i], bond_to_keep, sizeof(ble_addr_t)) == 0) continue;
        ble_store_util_delete_peer(&peers[i]);
    }
}

void BleHid::onConnEncrypted() {
    instance()._conn_encrypted = true;
}

void BleHid::onSubscribed(Cccd which, bool enabled) {
    BleHid &self = instance();

    bool &sub_flag = (which == Cccd::Input) ? self._input_subscribed : self._battery_subscribed;
    if (sub_flag == enabled) return;

    sub_flag = enabled;
    BLE_I("host %s %s", enabled ? "subscribed to" : "gone",
             (which == Cccd::Input) ? "input report" : "battery");
}

bool BleHid::onGapConnect(uint16_t conn_handle) {
    BleHid &self = instance();

    if (self._ended) return false;

    self._conn_handle = conn_handle;

    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn_handle, &desc) == 0) {
        self._last_peer = desc.peer_id_addr;
        BLE_I("link from %02x:%02x:%02x:%02x:%02x:%02x (id %d)",
                 desc.peer_id_addr.val[5], desc.peer_id_addr.val[4], desc.peer_id_addr.val[3],
                 desc.peer_id_addr.val[2], desc.peer_id_addr.val[1], desc.peer_id_addr.val[0],
                 desc.peer_id_addr.type);
    }

    if (!self._pairing_window) return true;

    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    if ((int32_t)(now_ms - self._pairing_deadline_ms) >= 0) { // end after pairing window
        self.endPairing();
        return true;
    }

    if (ble_gap_conn_find(conn_handle, &desc) != 0) return true;

    // a host that was bonded when the window opened must not take it, the user
    // opened the window to pair something else. The bond is only blocked for the
    // window, so aborting the window leaves the old host working.
    for (uint8_t i = 0; i < self._window_blocked_count; i++) {
        if (memcmp(&self._window_blocked[i], &desc.peer_id_addr, sizeof(ble_addr_t)) == 0) {
            BLE_I("pairing window: refusing the bonded peer");
            return false;
        }
    }

    return true;
}

void BleHid::onGapDisconnect() {
    BleHid &self = instance();
    self._want_faster_link = false;
    self._conn_handle = BLE_HS_CONN_HANDLE_NONE;
}

void BleHid::applyFasterLink() {
    if (!_want_faster_link) return;
    if (_conn_handle == BLE_HS_CONN_HANDLE_NONE || !_conn_encrypted) return;

    // one attempt per BLE_ITVL_RETRY_MS so a slow host has time to answer
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (_link_attempt > 0 && (now_ms - _link_attempt_ms) < BLE_ITVL_RETRY_MS) return;

    const uint16_t granted = getLinkIntervalMs();

    uint16_t want = 0;
    switch (_link_attempt) {
        case 0: want = BLE_FAST_ITVL_MIN; break;   // 7.5 ms
        case 1: want = BLE_ITVL_RETRY;    break;   // 11.25 ms
        default:                                   // out of options
            if (granted > (uint16_t)(BLE_ITVL_RETRY * 125 / 100)) {
                BLE_W("host kept the link at %ums, the fastest it allows", (unsigned)granted);
            } else {
                BLE_I("link settled at %ums", (unsigned)granted);
            }
            _want_faster_link = false;
            return;
    }

    if (granted != 0 && granted <= (uint16_t)(want * 125 / 100)) {
        _want_faster_link = false;
        return;
    }

    struct ble_gap_upd_params faster = {};
    faster.itvl_min            = want;
    faster.itvl_max            = want;
    faster.latency             = 0;
    faster.supervision_timeout = BLE_FAST_SUPERVISION_TIMEOUT;
    faster.min_ce_len          = 0;
    faster.max_ce_len          = 0;

#if ORBI_DEBUGGING
    const int rc = ble_gap_update_params(_conn_handle, &faster);
    BLE_I("asked for %.2f ms interval (attempt %u), rc=%d",
             (double)want * 1.25, (unsigned)_link_attempt, rc);
#endif

    _link_attempt++;
    _link_attempt_ms = now_ms;
}

uint16_t BleHid::getLinkIntervalMs() {
    if (_conn_handle == BLE_HS_CONN_HANDLE_NONE) return 0;

    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(_conn_handle, &desc) != 0) return 0;

    return (uint16_t)(desc.conn_itvl * 125 / 100); // 1.25 ms units to ms
}

void BleHid::onGapEncrypted(uint16_t conn_handle) {
    // the connection interval caps how fast reports can ever reach the host
    struct ble_gap_conn_desc link_desc;
    if (ble_gap_conn_find(conn_handle, &link_desc) == 0) {
#if ORBI_DEBUGGING
        // conn_itvl is in 1.25 ms units
        const uint32_t interval_us = (uint32_t)link_desc.conn_itvl * 1250;
        BLE_I("link interval %ums (%u Hz max), latency %u, timeout %ums",
                 (unsigned)(interval_us / 1000),
                 (unsigned)(1000000 / interval_us),
                 (unsigned)link_desc.conn_latency,
                 (unsigned)(link_desc.supervision_timeout * 10));
#endif
    }

    BleHid &self = instance();

    // flag faster link request and let the hid task send it
    self._want_faster_link = true;
    self._link_attempt = 0;

    if (!self._pairing_window) return;

    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn_handle, &desc) != 0) return;

    self._deleteOtherBonds(&desc.peer_id_addr);
    self._pairing_window = false;
    BLE_I("pairing done, other bonds dropped");
}

void BleHid::disconnect() {
    if (_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
}

void BleHid::beginPairing(uint32_t window_ms) {
    BLE_I("pairing window open");
    _ended = false;
    _pairing_window = true;
    _adv_suppressed = false;
    _pairing_deadline_ms = (uint32_t)(esp_timer_get_time() / 1000) + window_ms;

    // remember who must stay out for the duration of the window
    _window_blocked_count = 0;
    int blocked = 0;
    if (ble_store_util_bonded_peers(_window_blocked, &blocked, 4) == 0 && blocked > 0) {
        _window_blocked_count = (uint8_t)blocked;
    }

    // the old bond is kept, if nobody pairs during this window, the
    // previous host should still works. A host that lost its keys is handled in the
    // connect gate, where it is allowed to pair again.
    _connected          = false;
    _conn_encrypted     = false;
    _input_subscribed   = false;
    _battery_subscribed = false;

    if (_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        // the disconnect handler puts us back on the air
        ble_gap_terminate(_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    } else {
        // nothing was advertising after clearAllBonds, so start it here
        esp_hid_ble_gap_adv_start();
    }
}

void BleHid::endPairing() {
    BLE_I("pairing window closed");
    _pairing_window = false;
    _window_blocked_count = 0;
}

void BleHid::_eventCallback(void *, esp_event_base_t, int32_t id, void *) {
    BleHid &self = instance();

    switch (id) {
        case ESP_HIDD_START_EVENT:
            esp_hid_ble_gap_adv_start();
            break;
        case ESP_HIDD_CONNECT_EVENT:
            self._connected = true;
            HID::instance().clearButtons();   // a new link must not inherit old key state
            self._conn_encrypted = false;
            self._input_subscribed = false;
            self._battery_subscribed = false;
            break;
        case ESP_HIDD_DISCONNECT_EVENT:
            self._connected = false;
            self._conn_encrypted = false;
            self._input_subscribed = false;
            self._battery_subscribed = false;

            if (self._ended) break; // parked by end(), stays quiet until begin

            // a host that keeps retrying would make windows flicker between
            // connected and not connected, so stay silent for a moment TODO
            if (self._adv_suppressed) break; // stays quiet until beginPairing

            if (self._refused_peer && self._adv_timer != nullptr) {
                self._refused_peer = false;
                esp_timer_stop(self._adv_timer);
                esp_timer_start_once(self._adv_timer, 2000 * 1000);
            } else {
                esp_hid_ble_gap_adv_start();
            }
            break;
        default:
            break;
    }
}

void BleHid::_hostTask(void *) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}
