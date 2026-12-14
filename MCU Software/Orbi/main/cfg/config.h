#pragma once

#include <cstdint>


// NOTE: keep ORBI_VERSION and FW_XXXXX in sync
#define ORBI_VERSION "1.1.3"
#define FW_MAJOR 1u
#define FW_MINOR 1u
#define FW_PATCH 3u

// board rev
#define HW_REVISION  "Rev1.1"

#define ORBI_DEBUGGING 1   // 0 = normal firmware, 1 = test (see ORBI_TEST in main.cpp)



/*** Physical Parameters **********************************************/

// NOTE: The origin is on the center axis of PCB, on sensor hall plane

#define X 0
#define Y 1
#define Z 2

constexpr float CFG_MAGNET_RADIUS = 3.0f; // mm
constexpr float CFG_MAGNET_LENGTH = 6.0f; // mm
constexpr float CFG_MAGNET_BR_DEFAULT = 1450.0f; // mT. Standard NdFeB N52 magnet.

constexpr float CFG_U1_HALL_COORD[3] = { -14.289f, 8.25f, 0.0f }; // mm
constexpr float CFG_U2_HALL_COORD[3] = {  14.289f, 8.25f, 0.0f }; // mm
constexpr float CFG_U3_HALL_COORD[3] = {  0.0f   ,-16.5f, 0.0f }; // mm
constexpr const float* const CFG_SENSOR_COORDS[3] = {
    CFG_U1_HALL_COORD, CFG_U2_HALL_COORD, CFG_U3_HALL_COORD
};

constexpr float CFG_JOYSTICK_PIVOT_COORD[3] = { 0.0f, 0.0f, 21.85f };

constexpr float CFG_HALL_TO_MAGNET_BOTTOM_Z = 5.85f; // mm

/**********************************************************************/

/*** IO Pins **********************************************************/

constexpr uint8_t CFG_PIN_STATUS_LED = 10;   // on board 0603 led
constexpr uint8_t CFG_PIN_WS2812     = 45;   // RGB strip DI
constexpr uint8_t CFG_WS2812_COUNT   = 10;

constexpr uint8_t CFG_IIC_A_SDA = 6;         // sensor bus A: U1, U2
constexpr uint8_t CFG_IIC_A_SCL = 7;
constexpr uint8_t CFG_IIC_B_SDA = 13;        // sensor bus B: U3 + PMU
constexpr uint8_t CFG_IIC_B_SCL = 12;

constexpr uint8_t CFG_PIN_KEY1  = 39;
constexpr uint8_t CFG_PIN_KEY2  = 11;

constexpr uint8_t CFG_PIN_AXP_IRQ = 8;

/**********************************************************************/

/*** HID **********************************************************/

constexpr const char* CFG_DEFAULT_DEVICE_NAME = "Orbi SpaceMouse";
constexpr const char* CFG_MANUFACTURER_NAME   = "WilliTourt";
constexpr const char* CFG_PRODUCT_NAME        = "Orbi SpaceMouse";
constexpr uint16_t    CFG_VENDOR_ID           = 0x1209;
constexpr uint16_t    CFG_PRODUCT_ID          = 0x3D01;
constexpr uint16_t    CFG_HID_PRODUCT_VERSION = (FW_MAJOR << 8) | (FW_MINOR << 4) | FW_PATCH; // 0x0MajorMinorPatch

/**********************************************************************/

/*** Runtime Config ***************************************************/

// Everything below is what the PC-side app is allowed to change at runtime.
// Field order matters: it is stored as one blob, so adding a field needs a
// CFG_VERSION bump or the old blob has to be thrown away.
struct UserConfig {
    // ---- joystick / motion ----
    float    joystick_deadzone_mm    = 0.060f;  // per axis displacement deadzone
    float    joystick_deadzone_rad   = 0.0075f; // per axis rotation deadzone
    float    joystick_full_scale_mm  = 1.5f;    // push that maps to full hid travel
    float    joystick_full_scale_rad = 0.14f;   // tilt that maps to full hid travel
    uint8_t  joystick_invert_mask    = 0x36;    // bit0..2 = xyz, bit3..5 = rx,ry,rz

    // ---- rgb led ----
    bool     led_enabled         = true;
    uint8_t  led_brightness      = 30;       // percent, applied on top of every effect
    float    led_gamma           = 1.70f;    // srgb like response of the strip
    uint8_t  led_wb[3]           = { 227, 255, 145 }; // per channel gain, max = 255
    uint32_t led_color_plain     = 0x22ecdb; // 0xRRGGBB, used by the single colour effects
    uint8_t  led_joystick_effect = 0;        // Led::UsrEffect::Joystick
    bool     led_key_enabled     = true;     // key presses flash the strip at all
    uint8_t  led_key_mask        = 3;        // bit0 left key, bit1 right key flash
    uint16_t led_key_flash_ms    = 500;      // how long the flash fades out
    uint32_t led_color_key       = 0xffffff; // 0xRRGGBB, the key flash colour
    bool     led_builtin_led      = false;    // the 0603 on the board

    // ---- hid link ----
    uint8_t  hid_transport       = 0;   // 0 = auto, 1 = ble only, 2 = usb only
    char     hid_device_name[16] = "Orbi SpaceMouse"; // No \0

    // ---- behaviour ----
    uint16_t pairing_window_s        = 60;   // how long the pairing window stays open
    uint16_t link_encrypt_timeout_ms = 5000; // unencrypted link is dropped after this

    // ---- battery ----
    uint16_t pwr_charge_ma       = 1400; // 300..1800, 100 mA steps

    // ---- calibration, written back by Joystick::calibrate, PC only readable ----
    bool     calib_valid         = false;
    float    calib_br[3]         = { 0.0f, 0.0f, 0.0f }; // TODO
    float    calib_pose_zero[6]  = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f }; // TODO

    // ---- resv ----
    // uint8_t reserved            = 0;
};

static_assert(sizeof(UserConfig) == 108, "UserConfig layout changed, bump CFG_VERSION and update the protocol ver");

/**********************************************************************/



class Config {
    public:
        // mounts NVS and loads whatever is stored
        bool begin();

        bool load();
        bool save();
        
        void reset() {
            _blob.magic    = CFG_MAGIC;
            _blob.version  = CFG_VERSION;
            _blob.reserved = 0;
            _blob.cfg      = {};
        }

        UserConfig&       get()       { return _blob.cfg; }
        const UserConfig& get() const { return _blob.cfg; }

        static constexpr uint16_t CFG_VERSION = 7;

    private:
        // blob = magic + version + UserConfig
        struct Blob {
            uint32_t   magic;
            uint16_t   version;
            uint16_t   reserved; // keeps cfg aligned
            UserConfig cfg;
        } _blob;

        static constexpr uint32_t CFG_MAGIC        = 0x4F524249; // ORBI
        static constexpr const char* NVS_NAMESPACE = "orbi";
        static constexpr const char* NVS_KEY       = "user_cfg";

        bool _ready = false;
};
