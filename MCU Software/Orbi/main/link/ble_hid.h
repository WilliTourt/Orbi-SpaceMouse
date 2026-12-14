#pragma once

#include <cstdint>

#include "config.h"
#include "esp_hidd.h"
#include "nimble/ble.h"   // ble_addr_t

class BleHid {
    public:
        // which cccd the host just wrote
        enum class Cccd : uint8_t {
            Input,  // 0x2A4D report, this is the main data
            Battery // 0x2A19 battery level
        };

        static BleHid &instance();

        bool begin(const UserConfig *cfg);
        bool end();

        bool sendReport(const uint8_t *report, uint16_t len);
        void setBattery(uint8_t percent); // only available for ble

        bool isReady() const { return _dev != nullptr; }
        bool isConnected() const { return _connected; }
        bool isEncrypted() const { return _conn_encrypted; }
        bool isSubscribed() const { return _input_subscribed; }

        // current connection interval in ms, 0 when not connected
        uint16_t getLinkIntervalMs();
        // send the pending connection parameter request, call from a task
        void applyFasterLink();

        // drop the current link and advertise, the old bond stays until a new host finishes encryption
        void disconnect();   // drop the current link, used by the watchdog
        void clearAllBonds(); // forget every paired host, the link drops too
        void beginPairing(uint32_t window_ms);
        void endPairing();

        // called by the gap layer
        static void onConnEncrypted();   // host paired and the link is encrypted
        static void onSubscribed(Cccd which, bool enabled); // cccd written, false = unsubscribed
        static bool onGapConnect(uint16_t conn_handle);     // false = refuse the link
        static void onGapDisconnect();
        static void onGapEncrypted(uint16_t conn_handle);
        static void onEncryptionFailed(); // the host kept a key we no longer have, so forget the old bond

    private:
        // connection interval asked for after encryption, in 1.25 ms units.
        // 6 = 7.5 ms, 9 = 11.25 ms. The host may refuse; the hid task walks down
        // the list and keeps the fastest one it got.
        static constexpr uint16_t BLE_FAST_ITVL_MIN = 6;
        static constexpr uint16_t BLE_FAST_ITVL_MAX = 6;
        static constexpr uint16_t BLE_ITVL_RETRY = 9;      // 11.25 ms, second attempt
        static constexpr uint32_t BLE_ITVL_RETRY_MS = 3000; // wait this long before walking down
        // supervision timeout in 10 ms units
        static constexpr uint16_t BLE_FAST_SUPERVISION_TIMEOUT = 400;

        static constexpr const char* ADVERTISING_NAME = "Orbi SpaceMouse";

        // built from the bluetooth mac at runtime, unique per chip
        static constexpr char SERIAL_NUMBER_PREFIX[] = "ORBI";

        BleHid() = default;

        bool _peerIsBonded(const ble_addr_t *addr) const;
        void _deleteOtherBonds(const ble_addr_t *keep) const;

        static void _eventCallback(void *arg, esp_event_base_t base, int32_t id, void *data);
        static void _hostTask(void *param); // nimble_port_run(), (ATT, GATT, SM, GAP)

        esp_hidd_dev_t *_dev = nullptr;

        bool _ended               = false; // set by end(), stops advertising and refuses links
        bool _connected           = false; // something is connected, but nothing is usable
        bool _conn_encrypted      = false; // has paired and encrypted with host
        bool _input_subscribed    = false; // host wrote the report cccd, we may send now
        bool _battery_subscribed  = false; // host wrote the battery cccd
        bool _want_faster_link    = false; // set by the gap callback, sent by the hid task
        uint8_t _link_attempt     = 0;     // 0 = 7.5 ms, 1 = 11.25 ms, 2 = give up
        uint32_t _link_attempt_ms = 0;

        bool       _pairing_window = false;   // set by beginPairing()
        uint32_t   _pairing_deadline_ms = 0;  // the window expires on its own
        bool       _refused_peer   = false;   // the last connection was kicked out
        ble_addr_t _last_peer = {};           // the peer of the current link
        ble_addr_t _window_blocked[4] = {};   // when PC app request a pairing window, we block themselves
        uint8_t    _window_blocked_count = 0; // for now we have just one max count
        esp_timer_handle_t _adv_timer = nullptr; // quiet gap before advertising again
        
        // set by clearAllBonds: the host still has old keys and would retry
        // forever, so disable adv until the user opens a pairing window
        bool _adv_suppressed = false;
        uint16_t _conn_handle    = 0xFFFF; // BLE_HS_CONN_HANDLE_NONE

        uint8_t _battery = 100;
        char    _serial_number[17] = {};  // ORBI + 12 hex digits + \0

        static esp_hid_raw_report_map_t REPORT_MAPS;
};
