#pragma once

#include "config.h"

#include "esp_hidd.h"
#include "nimble/ble.h"   // ble_addr_t

/*** GATT Note *******************************************************************************************************************
 * 
 *  Basic sturcture:
 * 
 *  Profile
 *   └── Service
 *       └── Characteristic
 *               └── Descriptor
 * 
 *  Example tree:
 * 
 *  Profile
 *  │
 *  ├── [Handle: 0x0001] [UUID: 0x2800] (Service Decl) —— Generic Access (GAP)
 *  │   │   Value: 0x1800 (GAP Service "tag")
 *  │   │
 *  │   ├── [Handle: 0x0002] [UUID: 0x2803] (Characteristic Decl) —— Device Name
 *  │   │   │   Value: { Target value handle 0x0003, Property is Read, UUID is 0x2A00 }
 *  │   │   │   // five bytes: uint8_t property, uint16_t handle and uint16_t UUID
 *  │   │   │   // ↑ this is just a declaration to tell you that the handle, property, and UUID of value of this characteristic
 *  │   │   │
 *  │   │   └── [Handle: 0x0003] [UUID: 0x2A00] (Characteristic Value)
 *  │   │       Value: "Orbi" // this is true value
 *  │   │
 *  │   └── [Handle: 0x0004] [UUID: 0x2803] (Characteristic Decl) —— Appearance
 *  │       │   Value: { Target value handle 0x0005, Property is Read, UUID is 0x2A01 }
 *  │       │
 *  │       └── [Handle: 0x0005] [UUID: 0x2A01] (Characteristic Value)
 *  │           Value: 0x03C0 (HID Mouse tag)
 *  │
 *  ├── [Handle: 0x0006] [UUID: 0x2800] (Service Decl) —— Device Information (DIS)
 *  │   │   Value: 0x180A
 *  │   │
 *  │   ├── [Handle: 0x0007] [UUID: 0x2803] (Characteristic Decl) —— Manufacturer Name
 *  │   │   │   Value: { Target value handle 0x0008, Property is Read, UUID is 0x2A29 }
 *  │   │   │
 *  │   │   └── [Handle: 0x0008] [UUID: 0x2A29] (Characteristic Value)
 *  │   │       Value: "WilliTourt"
 *  │   │
 *  │   └── [Handle: 0x0009] [UUID: 0x2803] (Characteristic Decl) —— Model Number
 *  │       │   Value: { Target value handle 0x000A, Property is Read, UUID is 0x2A24 }
 *  │       │
 *  │       └── [Handle: 0x000A] [UUID: 0x2A24] (Characteristic Value)
 *  │           Value: "V1.0.0"
 *  │
 *  ├── [Handle: 0x000B] [UUID: 0x2800] (Service Decl) —— Battery Service (BAS)
 *  │   │   Value: 0x180F
 *  │   │
 *  │   └── [Handle: 0x000C] [UUID: 0x2803] (Characteristic Decl) —— Battery Level
 *  │       │   Value: { Target value handle 0x000D, Property is Read/Notify, UUID is 0x2A19 }
 *  │       │
 *  │       └── [Handle: 0x000D] [UUID: 0x2A19] (Characteristic Value)
 *  │           Value: 0-100 (uint8_t)
 *  │           │
 *  │           └── [Handle: 0x000E] [UUID: 0x2902] (Descriptor - CCCD) // Note: descriptor has no decl but a standalone attribute
 *  │               Value: [Host write 0x0001 (GATT Write Request) to allow battery notification]
 *  │
 *  └── [Handle: 0x000F] [UUID: 0x2800] (Service Decl) —— HID Service (HOGP)
 *      │   Value: 0x1812
 *      │
 *      ├── [Handle: 0x0010] [UUID: 0x2803] (Characteristic Decl) —— HID Information
 *      │   │   Value: { Target value handle 0x0011, Property is Read, UUID is 0x2A4A }
 *      │   │
 *      │   └── [Handle: 0x0011] [UUID: 0x2A4A] (Characteristic Value)
 *      │       Value: [...] // something about HID version and else
 *      │
 *      ├── [Handle: 0x0012] [UUID: 0x2803] (Characteristic Decl) —— Report Map
 *      │   │   Value: { Target value handle 0x0013, Property is Read, UUID is 0x2A4B }
 *      │   │
 *      │   └── [Handle: 0x0013] [UUID: 0x2A4B] (Characteristic Value)
 *      │       Value: [...] // (the report format definition)
 *      │       // report map is an array tells host which byte indicates what
 *      │
 *      ├── [Handle: 0x0014] [UUID: 0x2803] (Characteristic Decl) —— HID Control Point // host to device
 *      │   │   Value: { Target value handle 0x0015, Property is WriteNoResp, UUID is 0x2A4C }
 *      │   │
 *      │   └── [Handle: 0x0015] [UUID: 0x2A4C] (Characteristic Value)
 *      │       Value: [0x00 Suspend / 0x01 Exit Suspend]
 *      │
 *      ├── [Handle: 0x0016] [UUID: 0x2803] (Characteristic Decl) —— Protocol Mode
 *      │   │   Value: { Target value handle 0x0017, Property is Read/WriteNoResp, UUID is 0x2A4E }
 *      │   │
 *      │   └── [Handle: 0x0017] [UUID: 0x2A4E] (Characteristic Value)
 *      │       Value: [0x01 Report Protocol / 0x00 Boot Protocol]
 *      │
 *      ├── [Handle: 0x0018] [UUID: 0x2803] (Characteristic Decl) —— Input Report // this is REAL mouse data 0x2A4D
 *      │   │   Value: { Target value handle 0x0019, Property is Read/Notify, UUID is 0x2A4D }
 *      │   │
 *      │   └── [Handle: 0x0019] [UUID: 0x2A4D] (Characteristic Value)
 *      │      Value: [X/Y/Z/Rx/Ry/Rz and button byte]
 *      │      │
 *      │      ├── [Handle: 0x001A] [UUID: 0x2908] (Descriptor - Report Reference)
 *      │      │   Value: [Report ID=1, Report Type=1(Input)]
 *      │      │
 *      │      └── [Handle: 0x001B] [UUID: 0x2902] (Descriptor - CCCD)
 *      │          Value: [Host write 0x0001 to allow notification]
 *      │   
 *      └── (Output Report and else)
 * 
*********************************************************************************************************************************/

/*** USB HID Note *******************************************************************************************************************
 * 
 * Descriptor sturcture:
 * 
 * Device Descriptor (VID/PID, VER, some serial numbers) ->
 * Config Descriptor (total length, interface num, pwr)->
 * Interface Descriptor (no., endpoint num, type...) ->
 * Endpoint Descriptor (I/O op and address, trans type, max bytes per pack, I/O interval...) ->
 * (HID Descriptor) Report Descriptor (...so fuxking various)
 * 
 * https://www.usb.org/sites/default/files/hid1_11.pdf
 * https://www.usb.org/sites/default/files/hut1_7.pdf
 * 
 * Each depcriptor has about:
 *  - length
 *  - type
 *  - data
 * 
*********************************************************************************************************************************/



class HID {
    public:
        // which cccd the host just wrote
        enum class Cccd : uint8_t {
            Input,  // 0x2A4D report, this is the main data
            Battery // 0x2A19 battery level
    };

        enum class TransType : uint8_t {
            None,
            Auto,
            Ble,
            Usb
        };

        // use a pointer instead of copying it
        HID(const UserConfig *cfg);

        bool begin(TransType type);
        bool end(TransType type);

        // Must be called before forcing the download mode reset
        void releaseUsb();

        // drop the current link and advertise, the old bond stays until a new host finishes encryption
        void disconnect();   // drop the current link, used by the watchdog
        void clearAllBonds(); // forget every paired host, the link drops too
        void beginPairing(uint32_t window_ms);
        void endPairing();


        bool isReady() const { return _dev != nullptr; }
        bool isConnected() const { return _connected; }
        bool isEncrypted() const { return _conn_encrypted; }
        // current connection interval in ms, 0 when not connected
        uint16_t getLinkIntervalMs();
        // send the pending connection parameter request, call from a task
        void applyFasterLink();
        bool isSubscribed() const { return _input_subscribed; }
        TransType getTransType() const { return _trans_type; }

        void setPose(const float pose[6]); // x, y, z, rx, ry, rz
        void setButton(uint8_t bit, bool triggered); // bit0..2 = xyz, bit3..5 = rx,ry,rz
        void setBattery(uint8_t percent); // only available for ble
        bool send();

        // called by the gap layer
        static void onConnEncrypted();   // host paired and the link is encrypted
        static void onSubscribed(Cccd which, bool enabled); // cccd written, false = unsubscribed
        
        static bool onGapConnect(uint16_t conn_handle);     // false = refuse the link
        static void onGapDisconnect();
        static void onGapEncrypted(uint16_t conn_handle);
        static void onEncryptionFailed(); // the host kept a key we no longer have, so forget the old bond

    private:
        static HID* _inst;

        // connection interval asked for after encryption, in 1.25 ms units.
        // 6 = 7.5 ms, 9 = 11.25 ms. The host may refuse; the hid task walks down
        // the list and keeps the fastest one it got.
        static constexpr uint16_t BLE_FAST_ITVL_MIN = 6;
        static constexpr uint16_t BLE_FAST_ITVL_MAX = 6;
        static constexpr uint16_t BLE_ITVL_RETRY = 9;      // 11.25 ms, second attempt
        static constexpr uint32_t BLE_ITVL_RETRY_MS = 3000; // wait this long before walking down
        // supervision timeout in 10 ms units
        static constexpr uint16_t BLE_FAST_SUPERVISION_TIMEOUT = 400;

        static constexpr const char* ADVERTISING_NAME  = "Orbi SpaceMouse";
        static constexpr const char* DEVICE_NAME       = "Orbi SpaceMouse";
        static constexpr const char* MANUFACTURER_NAME = "WilliTourt";
        static constexpr uint16_t    VENDOR_ID         = 0x1209;
        static constexpr uint16_t    PRODUCT_ID        = 0x3D01;
        static constexpr uint16_t    VERSION           = 0x0100;     // 1.0.0

        // built from the bluetooth mac at runtime, unique per chip
        static constexpr char     SERIAL_NUMBER_PREFIX[] = "ORBI";

        static constexpr uint16_t HID_LOGICAL_MAXIMUM = 350;

        bool _beginBle();
        bool _beginUsb(); // TODO
        bool _endBle();
        bool _endUsb(); // TODO



        static void _eventCallback(void *arg, esp_event_base_t base, int32_t id, void *data);
        static void _hostTask(void *param); // nimble_port_run(), (ATT, GATT, SM, GAP)

        int16_t _pose2Report(float in, float deadzone, float max);

        bool _peerIsBonded(const ble_addr_t *addr) const;
        void _deleteOtherBonds(const ble_addr_t *keep) const;

        const UserConfig *_cfg = nullptr;

        TransType _trans_type = TransType::None;
        esp_hidd_dev_t *_dev  = nullptr;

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

        // the six axes after deadzone and full scale normalization, already in HID units,
        // and the button bits
        struct Report {
            int16_t pose[6];
            uint8_t buttons;        // bit 7-6: reserved, bit 5-3: key2, bit 2-0: key1
                                    // every key: single, double, and long press from MSB to LSB
        } _report = {};
        uint8_t _report_buf[13] = {};

        static constexpr uint8_t REPORT_MAP[] = {
            0x05, 0x01,                         // Usage Page (Generic Desktop)
            0x09, 0x08,                         // Usage (Multi-axis Controller)
            0xA1, 0x01,                         // Collection (Application)

            // 6-axis
            0x85, 0x01,                         // Report ID (1)
            0x16, 0xA2, 0xFE,                   // Logical Minimum (-350)
            0x26, 0x5E, 0x01,                   // Logical Maximum (350)
            0x09, 0x30, 0x09, 0x31, 0x09, 0x32, // X Y Z
            0x09, 0x33, 0x09, 0x34, 0x09, 0x35, // Rx Ry Rz
            0x75, 0x10,                         // Report Size (16)
            0x95, 0x06,                         // Report Count (6)
            0x81, 0x02,                         // Input (Data is Var, Abs)

            // buttons
            0x05, 0x09,                         // Usage Page (Button)
            0x19, 0x01,                         // Usage Minimum (1)
            0x29, 0x08,                         // Usage Maximum (8)
            0x15, 0x00,                         // Logical Minimum (0)
            0x25, 0x01,                         // Logical Maximum (1)
            0x75, 0x01,                         // Report Size (1)
            0x95, 0x08,                         // Report Count (8), but 2 bits from MSB are resserved
            0x81, 0x02,                         // Input (Data is Var, Abs)

            0xC0                                // End Collection
        };

        static esp_hid_raw_report_map_t REPORT_MAPS;
};
