#pragma once

#include <cstdint>



#define ORBI_VERSION "1.0.0"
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

/*** Runtime Config ***************************************************/

// Everything below is what the PC-side app is allowed to change at runtime.
struct UserConfig {
    // joystick
    float    joystick_deadzone_mm    = 0.06f;   // per axis displacement deadzone
    float    joystick_deadzone_rad   = 0.0075f; // per axis rotation deadzone
    float    joystick_speed_mm_s     = 60.0f;   // full travel of a 1 mm push (mm/s)
    float    joystick_speed_rad_s    = 2.0f;    // 1 rad tilt (rad/s)
    uint8_t  joystick_invert_mask    = 0;       // 1 means invert this axis, bit0..2 = xyz, bit3..5 = rx,ry,rz
    float    joystick_full_scale_mm  = 1.5f;    // max push, adjust on PC
    float    joystick_full_scale_rad = 0.14f;   // max rotation, adjust on PC

    // RGB LED
    uint8_t  led_brightness  = 30;   // percent
    uint32_t led_color_plain = 0x000000; // 0xRRGGBB
    bool     led_enabled     = true;

    // HID
    uint8_t  hid_transport = 0;         // 0 = auto, 1 = BLE only, 2 = USB only

    // calibration (written back by Joystick::calibrate)
    bool     calib_calibrated = false;
    float    calib_br[3] = { 0.0f, 0.0f, 0.0f };
    float    calib_pose_zero[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
};

/**********************************************************************/



class Config {
    public:
        // mounts NVS and loads whatever is stored
        bool begin();

        bool load();
        bool save();
        void reset() { _blob.cfg = {}; }

        UserConfig&       get()       { return _blob.cfg; }
        const UserConfig& get() const { return _blob.cfg; }

    private:
        // blob = magic + version + UserConfig
        struct Blob {
            uint16_t   magic;
            uint16_t   version;
            UserConfig cfg;
        } _blob;

        static constexpr const char* NVS_NAMESPACE = "orbi";
        static constexpr const char* NVS_KEY       = "user_cfg";

        static constexpr uint32_t CFG_MAGIC      = 0x4F524249; // ORBI
        static constexpr uint16_t CFG_VERSION    = 1;

        bool _ready = false;
};
