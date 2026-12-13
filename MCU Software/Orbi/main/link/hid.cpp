#include "hid.h"

#include "cfg_link.h"
#include "esp_hid_gap.h"
#include "services/gap/ble_svc_gap.h"
#include "host/ble_hs.h"
#include "services/dis/ble_svc_dis.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs_flash.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "host/ble_store.h"
#include "host/util/util.h"


#include <cmath>

#include "esp_log.h"

static const char *TAG = "HID";

extern "C" void ble_store_config_init(void);



extern "C" void HID_onConnectionEncrypted(void) {
    ESP_LOGI(TAG, "connection encrypted");
    HID::onConnEncrypted();
}

// which = 0 -> input report, 1 -> battery level
extern "C" void HID_onSubscribed(int which, int enabled) {
    HID::onSubscribed(which == 0 ? HID::Cccd::Input : HID::Cccd::Battery, enabled != 0);
}

extern "C" int HID_onGapConnect(uint16_t conn_handle) {
    return HID::onGapConnect(conn_handle) ? 1 : 0;
}

extern "C" void HID_onGapDisconnect(void) {
    HID::onGapDisconnect();
}

extern "C" void HID_onGapEncrypted(uint16_t conn_handle) {
    HID::onGapEncrypted(conn_handle);
}

extern "C" void HID_onEncryptionFailed(void) {
    HID::onEncryptionFailed();
}



HID *HID::_inst = nullptr;
esp_hid_raw_report_map_t HID::REPORT_MAPS = {
    hid_report::REPORT_MAP,
    hid_report::REPORT_MAP_SIZE
};

HID::HID(const UserConfig *cfg) : _cfg(cfg) {
    _inst = this;
    REPORT_MAPS = { hid_report::REPORT_MAP, hid_report::REPORT_MAP_SIZE };

    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_BT);
    snprintf(_serial_number, sizeof(_serial_number), "%s%02X%02X%02X%02X%02X%02X",
             SERIAL_NUMBER_PREFIX, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void HID::releaseUsb() {
    // TODO
}



bool HID::begin(TransType type) {
    bool ok = false;
    switch (type) {
        case TransType::Ble: ok = _beginBle(); break;
        case TransType::Usb: ok = _beginUsb(); break;
        default: return false;
    }
    if (ok) _trans_type = type;
    return ok;
}

bool HID::end(TransType type) {
    _trans_type = TransType::None;
    switch (type) {
        case TransType::Ble: return _endBle();
        case TransType::Usb: return _endUsb();
        default: return false;
    }
}

bool HID::_beginBle() {
    esp_err_t err = ESP_OK;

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
    if (_cfg != nullptr) {
        memcpy(device_name, _cfg->hid_device_name, sizeof(_cfg->hid_device_name));
        device_name[sizeof(_cfg->hid_device_name)] = '\0';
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

    esp_hid_device_config_t cfg = {};
    cfg.device_name = device_name;
    cfg.manufacturer_name = CFG_MANUFACTURER_NAME;
    cfg.product_id = CFG_PRODUCT_ID;
    cfg.report_maps = &REPORT_MAPS;
    cfg.report_maps_len = 1;
    cfg.serial_number = _serial_number;
    cfg.vendor_id = CFG_VENDOR_ID;
    cfg.version = CFG_HID_PRODUCT_VERSION;
    
    err = esp_hidd_dev_init(&cfg, ESP_HID_TRANSPORT_BLE, _eventCallback, &_dev); // write GATT database, register all services
    if (err != ESP_OK) return false;

    ble_svc_dis_hardware_revision_set(HW_REVISION);
    err = esp_hidd_dev_battery_set(_dev, _battery);
    if (err != ESP_OK) return false;

    if (!CFGLink::instance().registerService()) ESP_LOGE(TAG, "cfg service registration failed");
    CFGLink::instance().begin();

    // let the config blob travel in one packet where the host allows it
    ble_att_set_preferred_mtu(244 + 3);

    ble_store_config_init();
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr; // manage pairing data

    nimble_port_freertos_init(_hostTask); // nimble_port_run()
    return true;
}

bool HID::_peerIsBonded(const ble_addr_t *addr) const {
    ble_addr_t peers[8];
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, 8) != 0) return false;
    for (int i = 0; i < count; i++) {
        if (memcmp(&peers[i], addr, sizeof(ble_addr_t)) == 0) return true;
    }
    return false;
}

void HID::clearAllBonds() {
    ble_addr_t peers[8];
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, 8) == 0) {
        for (int i = 0; i < count; i++) ble_store_util_delete_peer(&peers[i]);
    }

    _refused_peer = false;
    ESP_LOGI(TAG, "cleared %d bond(s)", count);

    _adv_suppressed = true;
    if (_adv_timer != nullptr) esp_timer_stop(_adv_timer);
    ble_gap_adv_stop();

    disconnect();
}

void HID::onEncryptionFailed() {
    if (_inst == nullptr) return;
    ble_store_util_delete_peer(&_inst->_last_peer);
    ESP_LOGW(TAG, "encryption failed, dropped the old bond");
}

void HID::_deleteOtherBonds(const ble_addr_t *bond_to_keep) const {
    ble_addr_t peers[8];
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, 8) != 0) return;
    for (int i = 0; i < count; i++) {
        if (memcmp(&peers[i], bond_to_keep, sizeof(ble_addr_t)) == 0) continue;
        ble_store_util_delete_peer(&peers[i]);
    }
}



void HID::onConnEncrypted() {
    if (_inst) _inst->_conn_encrypted = true;
}

void HID::onSubscribed(Cccd which, bool enabled) {
    if (!_inst) return;

    bool &sub_flag = (which == Cccd::Input) ? _inst->_input_subscribed : _inst->_battery_subscribed;
    if (sub_flag == enabled) return;

    sub_flag = enabled;
    ESP_LOGI(TAG, "host %s %s", enabled ? "subscribed to" : "gone",
             (which == Cccd::Input) ? "input report" : "battery");
}

bool HID::onGapConnect(uint16_t conn_handle) {
    if (_inst == nullptr) return true;

    _inst->_conn_handle = conn_handle;

    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn_handle, &desc) == 0) {
        _inst->_last_peer = desc.peer_id_addr;
        ESP_LOGI(TAG, "link from %02x:%02x:%02x:%02x:%02x:%02x (id %d)",
                 desc.peer_id_addr.val[5], desc.peer_id_addr.val[4], desc.peer_id_addr.val[3],
                 desc.peer_id_addr.val[2], desc.peer_id_addr.val[1], desc.peer_id_addr.val[0],
                 desc.peer_id_addr.type);
    }

    if (!_inst->_pairing_window) return true;

    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    if ((int32_t)(now_ms - _inst->_pairing_deadline_ms) >= 0) { // end after pairing window
        _inst->endPairing();
        return true;
    }

    if (ble_gap_conn_find(conn_handle, &desc) != 0) return true;

    // a host that was bonded when the window opened must not take it, the user
    // opened the window to pair something else. The bond is only blocked for the
    // window, so aborting the window leaves the old host working.
    for (uint8_t i = 0; i < _inst->_window_blocked_count; i++) {
        if (memcmp(&_inst->_window_blocked[i], &desc.peer_id_addr, sizeof(ble_addr_t)) == 0) {
            ESP_LOGI(TAG, "pairing window: refusing the bonded peer");
            return false;
        }
    }

    return true;
}

void HID::onGapDisconnect() {
    if (_inst) _inst->_want_faster_link = false;

    if (_inst) _inst->_conn_handle = BLE_HS_CONN_HANDLE_NONE;
}

void HID::applyFasterLink() {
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
                ESP_LOGW(TAG, "host kept the link at %ums, the fastest it allows", (unsigned)granted);
            } else {
                ESP_LOGI(TAG, "link settled at %ums", (unsigned)granted);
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

    const int rc = ble_gap_update_params(_conn_handle, &faster);
    ESP_LOGI(TAG, "asked for %.2f ms interval (attempt %u), rc=%d",
             (double)want * 1.25, (unsigned)_link_attempt, rc);

    _link_attempt++;
    _link_attempt_ms = now_ms;
}

uint16_t HID::getLinkIntervalMs() {
    if (_conn_handle == BLE_HS_CONN_HANDLE_NONE) return 0;

    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(_conn_handle, &desc) != 0) return 0;

    return (uint16_t)(desc.conn_itvl * 125 / 100); // 1.25 ms units to ms
}

void HID::onGapEncrypted(uint16_t conn_handle) {
    // the connection interval caps how fast reports can ever reach the host
    struct ble_gap_conn_desc link_desc;
    if (ble_gap_conn_find(conn_handle, &link_desc) == 0) {
        // conn_itvl is in 1.25 ms units
        const uint32_t interval_us = (uint32_t)link_desc.conn_itvl * 1250;
        ESP_LOGI(TAG, "link interval %ums (%u Hz max), latency %u, timeout %ums",
                 (unsigned)(interval_us / 1000),
                 (unsigned)(1000000 / interval_us),
                 (unsigned)link_desc.conn_latency,
                 (unsigned)(link_desc.supervision_timeout * 10));
    }

    // flag faster link request and let the hid task send it
    if (_inst != nullptr) {
        _inst->_want_faster_link = true;
        _inst->_link_attempt = 0;
    }

    if (_inst == nullptr || !_inst->_pairing_window) return;

    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn_handle, &desc) != 0) return;

    _inst->_deleteOtherBonds(&desc.peer_id_addr);
    _inst->_pairing_window = false;
    ESP_LOGI(TAG, "pairing done, other bonds dropped");
}

void HID::disconnect() {
    if (_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
}

void HID::beginPairing(uint32_t window_ms) {
    ESP_LOGI(TAG, "pairing window open");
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

void HID::endPairing() {
    ESP_LOGI(TAG, "pairing window closed");
    _pairing_window = false;
    _window_blocked_count = 0;
}



bool HID::_beginUsb() { return false; }

bool HID::_endBle() {
    if (!_dev) return false;

    _connected = false;

    esp_hidd_dev_deinit(_dev);
    _dev = nullptr;

    nimble_port_stop();
    esp_hid_gap_deinit();
    return true;
}

bool HID::_endUsb() { return false; }





void HID::setButton(uint8_t bit, bool triggered) {
    if (bit > 7) return;

    if (triggered) _report.buttons |= static_cast<uint8_t>(1u << bit);
    else           _report.buttons &= static_cast<uint8_t>(~(1u << bit));
}

void HID::setPose(const float pose[6]) {
    float deadzone;
    float full_scale;
    for (int i = 0; i < 6; i++) {
        deadzone = (i < 3) ? _cfg->joystick_deadzone_mm : _cfg->joystick_deadzone_rad;
        full_scale = (i < 3) ? _cfg->joystick_full_scale_mm : _cfg->joystick_full_scale_rad;

        _report.pose[i] = _pose2Report(pose[i], deadzone, full_scale);
        if (_cfg->joystick_invert_mask & (1 << i)) _report.pose[i] = -_report.pose[i];
    }
}

void HID::setBattery(uint8_t percent) {
    if (percent > 100) percent = 100;
    if (percent == _battery) return;

    _battery = percent;
    if (_dev && _connected) esp_hidd_dev_battery_set(_dev, _battery);
}

bool HID::send() {
    if (!_dev || !_connected || !_input_subscribed) {
        _report.buttons = 0;
        return false;
    }

    for (int i = 0; i < 6; i++) { // minor endian
        _report_buf[i * 2] = static_cast<uint8_t>(_report.pose[i] & 0xFF);            // LSB
        _report_buf[i * 2 + 1] = static_cast<uint8_t>((_report.pose[i] >> 8) & 0xFF); // MSB
    }
    _report_buf[12] = _report.buttons;

    // for (int i = 0; i < 6; i++) _report.pose[i] = 0; // no need to clear pose
    _report.buttons = 0; // clear button events

    return esp_hidd_dev_input_set(_dev, 0, 1, _report_buf, sizeof(_report_buf)) == ESP_OK;
}



int16_t HID::_pose2Report(float in, float deadzone, float max) {
    const float absin = fabsf(in);
    if (absin < deadzone || max <= deadzone) return 0;

    float out = HID_LOGICAL_MAXIMUM * ((absin - deadzone) / (max - deadzone));

    // clamp the magnitude
    if (out > HID_LOGICAL_MAXIMUM) out = HID_LOGICAL_MAXIMUM;
    out = (in > 0) ? out : -out;

    return static_cast<int16_t>(out);
}

void HID::_eventCallback(void*, esp_event_base_t, int32_t id, void*) {
    switch (id) {
        case ESP_HIDD_START_EVENT:
            esp_hid_ble_gap_adv_start();
            break;
        case ESP_HIDD_CONNECT_EVENT:
            _inst->_connected = true;
            _inst->_report.buttons = 0;   // a new link must not inherit old key state
            _inst->_conn_encrypted = false;
            _inst->_input_subscribed = false;
            _inst->_battery_subscribed = false;
            break;
        case ESP_HIDD_DISCONNECT_EVENT:
            _inst->_connected = false;
            _inst->_conn_encrypted = false;
            _inst->_input_subscribed = false;
            _inst->_battery_subscribed = false;

            // a host that keeps retrying would make windows flicker between
            // connected and not connected, so stay silent for a moment
            if (_inst->_adv_suppressed) {
                break; // stays quiet until beginPairing
            }
            if (_inst->_refused_peer && _inst->_adv_timer != nullptr) {
                _inst->_refused_peer = false;
                esp_timer_stop(_inst->_adv_timer);
                esp_timer_start_once(_inst->_adv_timer, 2000 * 1000);
            } else {
                esp_hid_ble_gap_adv_start();
            }
            break;
        default:
            break;
    }
}

void HID::_hostTask(void*) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}
