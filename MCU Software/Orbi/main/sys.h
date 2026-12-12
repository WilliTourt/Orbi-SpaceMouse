#pragma once

#include <cstdint>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "config.h"
#include "hid.h"
#include "joystick.h"
#include "key.h"
#include "led.h"
#include "pwr.h"

#include "tasks.h"



class Sys {
    public:
        enum class State : uint8_t {
            Boot,
            SelfTest,
            Calibrating,
            Pairing,    // advertising, waiting for a host
            Running,
            Idle,       // no host, waiting
            Fault
        };

        // enum class Event : uint8_t {
        //     KeyEvent,
        //     HostConnected, HostDisconnected,
        //     CalibrationDone, CalibrationFailed,
        //     BatteryLow,
        //     UsbInserted, UsbRemoved
        // };

        // queue struct
        struct Message {
            enum class Source : uint8_t {
                Key, Joystick, Hid
            } src;
            union Event {
                tasks::KeyEvent key;
                tasks::JoystickEvent joy;
                tasks::HidEvent hid;
            } event;
        };

        static Sys& instance();

        // creates the objects and the five tasks; call once from app_main
        bool start();
        bool post(const Message& msg);

        // called by tasks.cpp after the tasks exist
        void attachTasks(TaskHandle_t joy, TaskHandle_t led, TaskHandle_t hid);

        State state() const  { return _state; }

        Config& config()     { return _cfg; }
        Led& led()           { return _led; }
        Joystick& joystick() { return _joy; }
        HID& hid()           { return _hid; }

        // used by the config link
        void applyUserConfig();      // push the current config into the drivers
        bool requestRecalibration(); // false when the device is busy
        void openPairingWindow(uint16_t seconds);

        // hard reboot, the usb port works as a flashing port again
        void enterUsbDownload();
        uint8_t pairingSecondsLeft() const;
        // report period the hid loop is currently using, read only for the PC
        uint16_t reportPeriodMs() const { return _hid_period_ms; }
        PWR& pwr()           { return _pwr; }

        // task bodies, called by tasks.cpp
        void sysLoop();
        void keyLoop();
        void joyLoop();
        void ledLoop();
        void hidLoop();

    private:
        Sys() : _hid(&_cfg.get()),
                _key1((gpio_num_t)CFG_PIN_KEY1),
                _key2((gpio_num_t)CFG_PIN_KEY2),
                _pwr(CFG_IIC_B_SDA, CFG_IIC_B_SCL) {}

        void _enterState(State s);
        // void _handleEvent(Event e);

        Led::SysStatusEffect _pickLedEffect(State s, uint8_t battery, bool usb, bool busy) const;

        Config   _cfg;
        HID      _hid;
        Led      _led;
        Key      _key1;
        Key      _key2;
        Joystick _joy;
        PWR      _pwr;

        TaskHandle_t _hid_task = nullptr;
        TaskHandle_t _led_task = nullptr;
        TaskHandle_t _joy_task = nullptr;

        // slow bookkeeping done inside sysLoop
        uint32_t _last_pwr_ms      = 0;
        uint8_t  _last_bat_percent = 0xFF;
        bool     _last_usb         = false;
        bool     _hid_connected    = false;
        bool     _hid_encrypted    = false;
        uint32_t _last_motion_ms   = 0; // any pose above the idle threshold

        // hid path statistics, debug only
#if ORBI_DEBUGGING
        // timing and rate counters
        uint32_t _hid_tx_ok      = 0;
        uint32_t _hid_tx_fail    = 0;
        uint32_t _hid_tx_last_ms = 0;
        uint32_t _hid_tx_max_gap_ms = 0;
        uint32_t _hid_stats_at_ms = 0;
        uint16_t _last_link_interval_ms = 0;

        // joystick solver cost, debug only
        uint64_t _joy_math_sum_us = 0;
        uint32_t _joy_math_max_us = 0;
        uint32_t _joy_math_count  = 0;

        static constexpr uint32_t JOY_SLOW_WARN_US = 40000; // a _joy.update() slower than this would have alarm log
        static constexpr uint32_t HID_GAP_WARN_MS  = 20;    // a send gap larger than this would have alarm log
#endif

        uint16_t _hid_period_ms    = tasks::HID_IDLE_PERIOD_MS; // report period in use
        uint32_t _joy_stats_at_ms  = 0;
        uint32_t _last_activity_ms = 0;         // last user activity timestamp
        uint32_t _pairing_deadline_ms = 0;
        uint32_t _unencrypted_timestamp_ms = 0; // link up but never encrypted
        bool     _joy_active       = false;

        State _state = State::Boot;

        // led policy
        Led::SysStatusEffect _last_led_effect  = Led::SysStatusEffect::Off;

        /*** Queues and notifications ***************************************/

        // queues
        QueueHandle_t _sys_event_queue  = nullptr; // joy/key/hid -> sys
        QueueHandle_t _hid_pose_queue   = nullptr; // joystick -> hid
        QueueHandle_t _led_pose_queue   = nullptr; // joystick -> led for tilt light effects
        QueueHandle_t _hid_bat_queue    = nullptr; // sys -> hid, battery val
        QueueHandle_t _led_syseff_queue = nullptr; // sys -> led, Led::SysStatusEffect (system status)

        // notifications
        // sys -> hid   key events (bits 5 - 0) and connection settings (bits higher)
        // sys -> led   key events (bits 5 - 0) and lp alarm (bit 6) and connection settings (bits higher)
        // sys -> joy   calibration notification (bit 0)

        // hid notification bits
        static constexpr uint32_t HID_BIT_KEY1_SHORT  = 1u << 0;
        static constexpr uint32_t HID_BIT_KEY1_DOUBLE = 1u << 1;
        static constexpr uint32_t HID_BIT_KEY1_LONG   = 1u << 2;
        static constexpr uint32_t HID_BIT_KEY2_SHORT  = 1u << 3;
        static constexpr uint32_t HID_BIT_KEY2_DOUBLE = 1u << 4;
        static constexpr uint32_t HID_BIT_KEY2_LONG   = 1u << 5;
        static constexpr uint32_t HID_BIT_USE_USB     = 1u << 6;
        static constexpr uint32_t HID_BIT_USE_BLE     = 1u << 7;

        // led notification bits
        // the led reacts to the press edge, click/double/long only feed hid
        static constexpr uint32_t LED_BIT_KEY1_PRESS  = 1u << 0;
        static constexpr uint32_t LED_BIT_KEY2_PRESS  = 1u << 1;
        static constexpr uint32_t LED_BIT_PAIR_DONE   = 1u << 6;
        static constexpr uint32_t LED_BIT_PAIRING     = 1u << 7;
        static constexpr uint32_t LED_BIT_PAIR_FAIL   = 1u << 8;

        // joy notification bits
        static constexpr uint32_t JOY_BIT_RECALIBRATE = 1u << 0;

        /********************************************************************/

        /*** Other constants ************************************************/

        // enter needs JOY_ACTIVE_TICKS samples in a row, leave needs JOY_IDLE_TICKS quiet samples
        // Enter/leave thresholds are for hysteresis
        static constexpr uint32_t JOY_ACTIVE_TICKS_MS = 6;             // 30ms
        static constexpr uint32_t JOY_IDLE_TICKS_MS   = 60;            // 300ms
        constexpr static float JOYSTICK_ACTIVE_THRESHOLD_MM  = 0.105f; // shaking peaks ~0.09
        constexpr static float JOYSTICK_ACTIVE_THRESHOLD_RAD = 0.095f; // shaking peaks ~0.08
        constexpr static float JOYSTICK_IDLE_THRESHOLD_MM    = 0.05f;  // rest noise ~0.02
        constexpr static float JOYSTICK_IDLE_THRESHOLD_RAD   = 0.004f; // rest noise ~0.001

        static constexpr uint8_t  LED_LOW_BATTERY_PERCENT = 20;
        static constexpr uint32_t LED_CHARGING_IDLE_MS    = 10000;
        static constexpr uint32_t KEY_BOTH_HOLD_MS        = 4000;
        static constexpr uint32_t KEY_BOTH_DOWNLOAD_MS    = 8000; // Both key hold for this long to reboot and download

        /********************************************************************/
};
