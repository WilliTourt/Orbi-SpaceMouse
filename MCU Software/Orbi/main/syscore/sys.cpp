#include "sys.h"

#include "ble_hid.h"
#include "usb_hid.h"
#include "cfg_ble.h"
#include "cfg_rw.h"

#include <cmath>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "soc/rtc_cntl_reg.h"
#include "esp_private/usb_phy.h"

#if ORBI_DEBUGGING
static const char *TAG = "SYS";
#endif



#if ORBI_DEBUGGING
#define SYS_I(fmt, ...) ESP_LOGI(TAG, fmt, ##__VA_ARGS__)
#define SYS_W(fmt, ...) ESP_LOGW(TAG, fmt, ##__VA_ARGS__)
#define SYS_E(fmt, ...) ESP_LOGE(TAG, fmt, ##__VA_ARGS__)
#else
#define SYS_I(fmt, ...) do {} while (0)
#define SYS_W(fmt, ...) do {} while (0)
#define SYS_E(fmt, ...) do {} while (0)
#endif

static inline uint32_t now_ms() { return (uint32_t)(esp_timer_get_time() / 1000); }

#if ORBI_DEBUGGING
static const char* state_name(Sys::State s) {
    switch (s) {
        case Sys::State::Boot:        return "boot";
        case Sys::State::SelfTest:    return "selftest";
        case Sys::State::Calibrating: return "calibrating";
        case Sys::State::Pairing:     return "pairing";
        case Sys::State::Running:     return "running";
        case Sys::State::Idle:        return "idle";
        case Sys::State::Fault:       return "fault";
    }
    return "?";
}
#endif

Sys& Sys::instance() {
    static Sys s;
    return s;
}

bool Sys::start() {

    _hid.setConfig(&_cfg.get());

    // 1. config first, everything else reads it
    if (!_cfg.begin()) {
        SYS_W("config: defaults in use, nothing loaded from nvs");
    } else {
        SYS_I("config: ok");
    }

    // 2. lights
    if (!_led.begin(CFG_PIN_WS2812, CFG_WS2812_COUNT)) SYS_E("led: begin failed");
    else                                                  SYS_I("led: ok (%u leds)", CFG_WS2812_COUNT);
    applyUserConfig();
    _led.reactEvent(Led::SysEventEffect::Boot);

    _enterState(State::SelfTest);
    // 3. power, so the rails and charging are known good
    if (!_pwr.begin(CFG_PIN_AXP_IRQ, _cfg.get().pwr_charge_ma)) {
        SYS_E("pwr: begin failed");
    } else {
        SYS_I("pwr: ok, bat %umV %u%% usb=%d",
              _pwr.getMillivolts(), _pwr.getPercent(), (int)_pwr.isUsbIn());
    }

    // 4. keys
    if (!_key1.begin()) SYS_E("key1: begin failed");
    if (!_key2.begin()) SYS_E("key2: begin failed");
    SYS_I("keys: done");

    // 5. calibrate right away, the stick is at rest on boot
    if (!_joy.begin()) {
        SYS_E("joy: sensor init failed");
        _enterState(State::Fault);
    } else {
        SYS_I("joy: sensors ok");
        // calibration runs in the joystick task to not block
        _enterState(State::Calibrating);
    }

    // 6. host link, the transport follows usb in/out: see HID_BIT_USE_USB/BLE
    if (!_hid.begin(_cfg.get().hid_transport == 2 ? HID::TransType::Usb : HID::TransType::Ble)) {
        SYS_E("hid begin failed, transport=%u", (unsigned)_cfg.get().hid_transport);
    } else {
        SYS_I("hid started, waiting for advertisement to begin");
    }

    _sys_event_queue  = xQueueCreate(16, sizeof(Message));
    _hid_pose_queue   = xQueueCreate( 1, sizeof(Motion::Pose)); 
    _led_pose_queue   = xQueueCreate( 1, sizeof(Motion::Pose)); 
    _hid_bat_queue    = xQueueCreate( 4, sizeof(uint8_t));
    _led_syseff_queue = xQueueCreate( 1, sizeof(Led::SysStatusEffect));
    if (_sys_event_queue == nullptr || _hid_pose_queue == nullptr ||
        _led_pose_queue == nullptr || _hid_bat_queue == nullptr ||
        _led_syseff_queue == nullptr) {
        _enterState(State::Fault);
        return false;
    }

    // WARNING: AFTER tasks::start(), ALL OBJECTS SETTER MUST NOT BE CALLED IN SYSTEM TASK
    // EACH OBJECT (_key, _led, _hid, _joystick) IS ONLY MANAGED BY THAT SPECIAIZED TASK 

    if (!tasks::start()) {
        SYS_E("tasks: creation failed");
        _enterState(State::Fault);
        return false;
    }
    SYS_I("boot done, state %s", state_name(_state));

    requestRecalibration(); // ask the joystick task to calibrate once it is running
    return true;
}

bool Sys::post(const Message& msg) {
    if (_sys_event_queue == nullptr) return false;

    // never block the caller
    return (xQueueSend(_sys_event_queue, &msg, 0) == pdTRUE);
}

void Sys::attachTasks(TaskHandle_t joy, TaskHandle_t led, TaskHandle_t hid) {
    _joy_task = joy;
    _led_task = led;
    _hid_task = hid;
}

void Sys::_enterState(State s) {
    if (_state == s) return;
    SYS_I("state %s -> %s", state_name(_state), state_name(s));
    _state = s;
}

// Overrides first, then the background effect of the state, then the charging
Led::SysStatusEffect Sys::_pickLedEffect(State s, uint8_t battery, bool usb, bool busy) const {
    if (s == State::Fault) return Led::SysStatusEffect::Error;
    if (battery < LED_LOW_BATTERY_PERCENT) return Led::SysStatusEffect::LowBattery;

    switch (s) {
        case State::Running:
            if (usb && !busy && _pwr.isCharging()) return Led::SysStatusEffect::Charging;
            return Led::SysStatusEffect::ReadyUsrEffect;
        case State::Calibrating: return Led::SysStatusEffect::Calibrating;
        case State::Pairing:     return Led::SysStatusEffect::Pairing;
        case State::Idle:        return Led::SysStatusEffect::Idle;
        case State::Boot:
        case State::SelfTest:
        default:                 return Led::SysStatusEffect::Idle;
    }
}



// void Sys::_handleEvent(Event e) {
//     switch (e) { 
//             case Event::KeyEvent: {
//                 break;
//             }
//             case Event::HostConnected: {
//                 break;
//             }
//             case Event::HostDisconnected: {
//                 break;
//             }
//             case Event::CalibrationDone: {       
//                 break;
//             }
//             case Event::CalibrationFailed: {      
//                 break;
//             }
//             case Event::BatteryLow: {           
//                 break;
//             }
//             case Event::UsbInserted: {                
//                 break;
//             }
//             case Event::UsbRemoved: {               
//                 break;
//             }
//     }
// }





void Sys::applyUserConfig() {
    const UserConfig &uc = _cfg.get();

    _led.setBasicBrightness(uc.led_enabled ? uc.led_brightness : 0);
    _led.setGamma(uc.led_gamma);
    _led.setWhiteBalance(uc.led_wb[0], uc.led_wb[1], uc.led_wb[2]);
    _led.setPlainColor((uint8_t)(uc.led_color_plain >> 16),
                       (uint8_t)(uc.led_color_plain >> 8),
                       (uint8_t)(uc.led_color_plain));
    _led.setUserEffect(Led::UserEffect{ static_cast<Led::UserEffect::Joystick>(
        uc.led_joystick_effect <= (uint8_t)Led::UserEffect::Joystick::TiltFollowRainbow
            ? uc.led_joystick_effect : 0) });
    _led.setKeyFlash(uc.led_key_enabled, uc.led_key_mask, uc.led_color_key, uc.led_key_flash_ms);
}

bool Sys::requestRecalibration() {
    if (_joy_task == nullptr) return false;
    if (_state == State::Pairing || _state == State::Fault) return false;

    _enterState(State::Calibrating);
    xTaskNotify(_joy_task, JOY_BIT_RECALIBRATE, eSetBits);
    SYS_I("calibration requested");
    return true;
}

void Sys::enterUsbDownload() {

    // https://github.com/espressif/arduino-esp32/issues/10204
    UsbHid::instance().end();

    // tinyusb put the shared phy on the otg controller. the rom download mode
    // uses usb-serial-jtag, reset phy back before resetting
    // https://github.com/espressif/esp-idf/pull/15932
    usb_phy_handle_t serial_phy = nullptr;
    usb_phy_config_t serial_conf = {};
    serial_conf.controller = USB_PHY_CTRL_SERIAL_JTAG;
    serial_conf.target     = USB_PHY_TARGET_INT;
    usb_new_phy(&serial_conf, &serial_phy);

    vTaskDelay(pdMS_TO_TICKS(350));

    _led.forceStatusEffect(Led::SysStatusEffect::UsbDownload);
    _led.update();

    REG_SET_BIT(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
    SYS_W("USB DOWNLOAD MODE FORCED, RESTARTING...");

    esp_restart();
}

void Sys::openPairingWindow(uint16_t seconds) {
    if (seconds == 0) seconds = 60;

    _pairing_deadline_ms = now_ms() + (uint32_t)seconds * 1000;
    BleHid::instance().beginPairing((uint32_t)seconds * 1000);
    _enterState(State::Pairing);
    SYS_I("pairing window opened for %us", (unsigned)seconds);
}

uint8_t Sys::pairingSecondsLeft() const {
    if (_state != State::Pairing) return 0;

    const int32_t left_ms = (int32_t)(_pairing_deadline_ms - now_ms());
    if (left_ms <= 0) return 0;

    const uint32_t seconds = (uint32_t)left_ms / 1000;
    return (uint8_t)(seconds > 255 ? 255 : seconds);
}

void Sys::sysLoop() {
    Message msg = {};

    for (;;) {
        if (xQueueReceive(_sys_event_queue, &msg, pdMS_TO_TICKS(100)) == pdTRUE) {
            switch (msg.src) {
                case Message::Source::Hid: {
                    switch (msg.event.hid) {
                        case tasks::HidEvent::Connected:
                            SYS_I("host connected");
                            // the refused peer shows up as connected too, so a
                            // pairing window only listens to encryption success
                            if (_state == State::Pairing) break;
                            // a link alone is not a usable host, wait until it is
                            // encrypted, otherwise the state machine lies
                            if (BleHid::instance().isEncrypted() && _led_task) xTaskNotify(_led_task, LED_BIT_PAIR_DONE, eSetBits);
                            break;

                        case tasks::HidEvent::Encrypted:
                            SYS_I("host encrypted");
                            // a pairing window finishes in the slow loop below
                            if (_state == State::Pairing) break;
                            if (_led_task) xTaskNotify(_led_task, LED_BIT_PAIR_DONE, eSetBits);
                            break;

                        case tasks::HidEvent::Disconnected:
                            SYS_I("host disconnected");
                            if (_state == State::Pairing) break;
                            if (_state == State::Running) _enterState(State::Idle);
                            break;

                        // the hid task owns the transport switch
                        case tasks::HidEvent::TransChangedToUSB:
                            SYS_I("transport -> usb");
                            break;

                        case tasks::HidEvent::TransChangedToBLE:
                            SYS_I("transport -> ble");
                            break;
                        
                        default: break;
                    }
                    break;
                }

                case Message::Source::Joystick: {
                    switch (msg.event.joy) {
                        case tasks::JoystickEvent::Active:
                            _joy_active = true;
                            _last_activity_ms = now_ms();
                            break;

                        case tasks::JoystickEvent::Idle:
                            _joy_active = false;
                            _last_activity_ms = now_ms();
                            break;

                        case tasks::JoystickEvent::CalibOk: {
                            SYS_I("joy calibrated");

                            // keep what calibration measured: the magnet strength
                            // is a health figure the PC can show
                            float br[3] = {};
                            float zero[6] = {};
                            _joy.getCalibration(br, zero);

                            UserConfig &uc = _cfg.get();
                            memcpy(uc.calib_br, br, sizeof(br));
                            memcpy(uc.calib_pose_zero, zero, sizeof(zero));
                            uc.calib_valid = true;
                            _cfg.save();

                            SYS_I("joy br %.1f/%.1f/%.1f, zero %.3f/%.3f/%.3f",
                                  (double)br[0], (double)br[1], (double)br[2],
                                  (double)zero[0], (double)zero[1], (double)zero[2]);

                            // usable only with a host, otherwise wait in idle
                            _enterState(BleHid::instance().isEncrypted() ? State::Running : State::Idle);
                            break;
                        }

                        case tasks::JoystickEvent::CalibFailed:
                            SYS_W("joy calibration failed");
                            _enterState(State::Fault);
                            break;

                        default: break;
                    }
                    break;
                }

                case Message::Source::Key: {
                    _last_activity_ms = now_ms();
                    // hid button bits: 0..2 = key1 click/double/long, 3..5 = key2
                    switch (msg.event.key) {
                        case tasks::KeyEvent::Key1_Press:
                            if (_led_task) xTaskNotify(_led_task, LED_BIT_KEY1_PRESS, eSetBits);
                            break;

                        case tasks::KeyEvent::Key1_Click:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY1_SHORT, eSetBits);
                            break;

                        case tasks::KeyEvent::Key2_Press:
                            if (_led_task) xTaskNotify(_led_task, LED_BIT_KEY2_PRESS, eSetBits);
                            break;

                        case tasks::KeyEvent::Key1_Double:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY1_DOUBLE, eSetBits);
                            break;

                        case tasks::KeyEvent::Key1_Long:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY1_LONG, eSetBits);
                            break;

                        case tasks::KeyEvent::Key2_Click:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY2_SHORT, eSetBits);
                            break;

                        case tasks::KeyEvent::Key2_Double:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY2_DOUBLE, eSetBits);
                            break;

                        case tasks::KeyEvent::Key2_Long:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY2_LONG, eSetBits);
                            break;

                        case tasks::KeyEvent::Both_Download:
                            SYS_W("BOTH KEY HELD FOR LONG TIME, GOING TO REBOOT TO DOWNLOAD MODE!");
                            enterUsbDownload();
                            break;

                        case tasks::KeyEvent::Both_Long:
                            SYS_I("received KeyEvent::Both_Long, entering pairing");
                            BleHid::instance().beginPairing((uint32_t)_cfg.get().pairing_window_s * 1000);
                            _pairing_deadline_ms = now_ms() + (uint32_t)_cfg.get().pairing_window_s * 1000;
                            _enterState(State::Pairing);
                            break;

                        default: SYS_W("received KeyEvent::None, maybe pairing combo"); break;
                    }
                    break;
                }
            }
        }

        // encryption finishes after the connect event, so state move to running
        // a mounted usb host is already usable, there is nothing to encrypt
        if (_state == State::Idle && (BleHid::instance().isEncrypted() || UsbHid::instance().isMounted())) {
            SYS_I("host ready");
            _enterState(State::Running);
        }

        // usb unplugged while ble is not connected: nothing to talk to anymore
        if (_state == State::Running && !BleHid::instance().isEncrypted() && !UsbHid::instance().isMounted()) {
            SYS_I("host gone");
            _enterState(State::Idle);
        }

        // a host that connects with a key we no longer have never gets past
        // encryption, it would sit there as a ghost connection
        if (BleHid::instance().isConnected() && !BleHid::instance().isEncrypted()) {
            const uint32_t now = now_ms();
            if (_unencrypted_timestamp_ms == 0) {
                _unencrypted_timestamp_ms = now;
            } else if ((now - _unencrypted_timestamp_ms) > _cfg.get().link_encrypt_timeout_ms) {
                SYS_W("link stayed unencrypted, dropping it");
                BleHid::instance().disconnect();
                _unencrypted_timestamp_ms = 0;
            }
        } else {
            _unencrypted_timestamp_ms = 0;
        }

        if (_state == State::Pairing) {
            if (BleHid::instance().isEncrypted()) {
                SYS_I("pairing done, new host encrypted");
                BleHid::instance().endPairing();
                if (_led_task) xTaskNotify(_led_task, LED_BIT_PAIR_DONE, eSetBits);
                _enterState(State::Running);
            } else if ((int32_t)(now_ms() - _pairing_deadline_ms) >= 0) {
                SYS_I("pairing window closed, nobody showed up");
                BleHid::instance().endPairing();
                if (_led_task) xTaskNotify(_led_task, LED_BIT_PAIR_FAIL, eSetBits);
                _enterState(State::Idle);
            }
        }

        // other slow things (PWR, ...)
        const uint32_t now = now_ms();
        if ((now - _last_pwr_ms) >= 1000) {
            _last_pwr_ms = now;

            if (_pwr.update()) {
                const uint8_t bat_percent = _pwr.getPercent();
                if (bat_percent != _last_bat_percent) {
                    // SYS_I("bat %u%% (%umV) charging=%d usb=%d",
                    //       bat_percent, _pwr.getMillivolts(),
                    //       (int)_pwr.isCharging(), (int)_pwr.isUsbIn());
                    _last_bat_percent = bat_percent;
                    xQueueSend(_hid_bat_queue, &bat_percent, 0);
                }
                // SYS_I("bat %umV %umA/-%umA usb=%d chg=%d done=%d", _pwr.getMillivolts(), _pwr.getMilliampsCharge(), _pwr.getMilliampsDischarge(), _pwr.isUsbIn(), _pwr.isCharging(), _pwr.isChargeDone());

                if (_pwr.getEvents().low_battery && _led_task) {
                    SYS_W("battery low");
                    const Led::SysStatusEffect low = Led::SysStatusEffect::LowBattery;
                    xQueueOverwrite(_led_syseff_queue, &low);
                }
                if (_pwr.getEvents().usb_plugged || _pwr.getEvents().usb_unplugged) {
                    _last_usb = _pwr.isUsbIn();
                    SYS_I("usb %s", _last_usb ? "plugged" : "removed");
                    // usb in -> wired connection, otherwise wireless
                    if (_hid_task) {
                        xTaskNotify(_hid_task, _last_usb ? HID_BIT_USE_USB : HID_BIT_USE_BLE, eSetBits);
                    }
                }
                _pwr.clearEvents();
            }
        }

        CfgBle::instance().update();

        // the board led follows the config and lights up only when
        // the device is actually working
        // _led.setBuiltinLed(_cfg.get().led_builtin_led && _state == State::Running);

        const Led::SysStatusEffect effect =
            _pickLedEffect(_state, _pwr.getPercent(), _pwr.isUsbIn(),
                          _joy_active || (now_ms() - _last_motion_ms) < LED_CHARGING_IDLE_MS ||
                          (now_ms() - _last_activity_ms) < LED_CHARGING_IDLE_MS);
        if (effect != _last_led_effect) {
            _last_led_effect = effect;
            xQueueOverwrite(_led_syseff_queue, &effect);
        }
    }
}

void Sys::keyLoop() {
    TickType_t last = xTaskGetTickCount();
    Key *keys[2] = { &_key1, &_key2 };
    Message msg = {};

    typedef tasks::KeyEvent tskKeyEvent;

    // both keys held together for KEY_BOTH_HOLD_MS enters pairing
    // KEY_BOTH_DOWNLOAD_MS for download mode
    uint32_t both_down_timestamp = 0;
    bool     pairing_fired = false;
    bool     download_fired = false;

    for (;;) {

        const uint32_t now = now_ms();
        if (_key1.isDown() && _key2.isDown()) {
            if (both_down_timestamp == 0) both_down_timestamp = now;

            const uint32_t delta = now - both_down_timestamp;

            if (!download_fired && delta >= KEY_BOTH_DOWNLOAD_MS) {
                download_fired = true;
                Message combo = {};
                combo.src = Message::Source::Key;
                combo.event.key = tskKeyEvent::Both_Download;
                post(combo);
            } else if (!pairing_fired && delta >= KEY_BOTH_HOLD_MS) {
                pairing_fired = true;
                Message combo = {};
                combo.src = Message::Source::Key;
                combo.event.key = tskKeyEvent::Both_Long;
                post(combo);
            }
        } else {
            both_down_timestamp = 0;
            pairing_fired = false;
            download_fired = false;
        }

        for (int i = 0; i < 2; i++) {
            keys[i]->update();

            msg.src = Message::Source::Key;
            if      (keys[i]->isPressed())       { msg.event.key = (i ? tskKeyEvent::Key2_Press  : tskKeyEvent::Key1_Press);  }
            else if (keys[i]->isSingleClicked()) { msg.event.key = (i ? tskKeyEvent::Key2_Click  : tskKeyEvent::Key1_Click);  }
            else if (keys[i]->isDoubleClicked()) { msg.event.key = (i ? tskKeyEvent::Key2_Double : tskKeyEvent::Key1_Double); }
            else if (keys[i]->isLongPressed())   { msg.event.key = (i ? tskKeyEvent::Key2_Long   : tskKeyEvent::Key1_Long);   }
            else { msg.event.key = tskKeyEvent::None; }

            // both keys down is the pairing combo, so set tskKeyEvent::None to ignore it
            if (msg.event.key == tskKeyEvent::Key1_Long && _key2.isDown()) msg.event.key = tskKeyEvent::None;
            if (msg.event.key == tskKeyEvent::Key2_Long && _key1.isDown()) msg.event.key = tskKeyEvent::None;

            if (msg.event.key != tskKeyEvent::None) post(msg);
        }
        vTaskDelayUntil(&last, pdMS_TO_TICKS(tasks::KEY_PERIOD_MS));
    }
}

void Sys::joyLoop() {
    TickType_t last = xTaskGetTickCount();
    Motion::Pose pose_now;
    Message msg = {};

    bool active = false;
    uint32_t quiet_ticks = JOY_IDLE_TICKS_MS; // start as idle
    uint32_t loud_ticks  = 0;

    typedef tasks::JoystickEvent tskJoyEvent;

    for (;;) {
        
        // sys asked for a recalibration, it returns once the zero is captured
        if (ulTaskNotifyTake(pdTRUE, 0) > 0) {
            Message calib = {};
            calib.src = Message::Source::Joystick;
            calib.event.joy = _joy.calibrate() ? tskJoyEvent::CalibOk
                                               : tskJoyEvent::CalibFailed;
            post(calib);
        }

#if ORBI_DEBUGGING
        const int64_t math_start_us = esp_timer_get_time();
        _joy.update();
        const uint32_t math_us = (uint32_t)(esp_timer_get_time() - math_start_us);

        _joy_math_sum_us += math_us;
        if (math_us > _joy_math_max_us) _joy_math_max_us = math_us;
        _joy_math_count++;
        if ((now_ms() - _joy_stats_at_ms) >= 1000) {
            if (_joy_math_max_us > JOY_SLOW_WARN_US) {
                SYS_W("joy slow: max %uus avg %uus, res %.2f, %u calls/s",
                      (unsigned)_joy_math_max_us,
                      (unsigned)(_joy_math_sum_us / (_joy_math_count ? _joy_math_count : 1)),
                      (double)_joy.getResidual(),
                      (unsigned)_joy_math_count);
            }
            _joy_math_sum_us = 0;
            _joy_math_max_us = 0;
            _joy_math_count = 0;
            _joy_stats_at_ms = now_ms();
        }
#else
        _joy.update();
#endif

        pose_now = _joy.getPose();

        xQueueOverwrite(_hid_pose_queue, &pose_now);
        xQueueOverwrite(_led_pose_queue, &pose_now);

        const float abs_x  = fabsf(pose_now.x),  abs_y  = fabsf(pose_now.y),  abs_z  = fabsf(pose_now.z);
        const float abs_rx = fabsf(pose_now.rx), abs_ry = fabsf(pose_now.ry), abs_rz = fabsf(pose_now.rz);

        // Enter/leave thresholds are for hysteresis
        const bool above_active = (abs_x > JOYSTICK_ACTIVE_THRESHOLD_MM || abs_y > JOYSTICK_ACTIVE_THRESHOLD_MM ||
                                   abs_z > JOYSTICK_ACTIVE_THRESHOLD_MM || abs_rx > JOYSTICK_ACTIVE_THRESHOLD_RAD ||
                                   abs_ry > JOYSTICK_ACTIVE_THRESHOLD_RAD || abs_rz > JOYSTICK_ACTIVE_THRESHOLD_RAD);
        const bool above_idle   = (abs_x > JOYSTICK_IDLE_THRESHOLD_MM || abs_y > JOYSTICK_IDLE_THRESHOLD_MM ||
                                   abs_z > JOYSTICK_IDLE_THRESHOLD_MM || abs_rx > JOYSTICK_IDLE_THRESHOLD_RAD ||
                                   abs_ry > JOYSTICK_IDLE_THRESHOLD_RAD || abs_rz > JOYSTICK_IDLE_THRESHOLD_RAD);
        // anything above the rest noise counts as the user touching the stick,
        // the shake thresholds below are for waking, not for this
        if (above_idle) _last_motion_ms = now_ms();

        bool active_now = active;
        if (active) {
            // leaving has to stay quiet for a while
            if (above_idle) {
                quiet_ticks = 0;
            } else if (quiet_ticks < JOY_IDLE_TICKS_MS) {
                quiet_ticks++;
            }
            if (quiet_ticks >= JOY_IDLE_TICKS_MS) active_now = false;
        } else {
            // entering needs a few samples in a row
            if (above_active) {
                if (loud_ticks < JOY_ACTIVE_TICKS_MS) loud_ticks++;
            } else {
                loud_ticks = 0;
            }
            if (loud_ticks >= JOY_ACTIVE_TICKS_MS) active_now = true;
        }

        msg.src = Message::Source::Joystick;
        msg.event.joy = active_now ? tskJoyEvent::Active : tskJoyEvent::Idle;
        if (active_now != active) {
            active = active_now;
            if (active) quiet_ticks = 0;
            else        loud_ticks = 0;
            post(msg);
        }

        vTaskDelayUntil(&last, pdMS_TO_TICKS(tasks::JOY_PERIOD_MS));
    }
}

void Sys::ledLoop() {
    TickType_t last = xTaskGetTickCount();
    Motion::Pose pose_now;
    uint32_t notif_bits = 0;

    typedef Led::UserEffect::Joystick LedJoystickEffect;

    for (;;) {
        // effect changes queue
        Led::SysStatusEffect sys_eff = _led.getStatusEffect();
        if (xQueueReceive(_led_syseff_queue, &sys_eff, 0) == pdTRUE) {
            _led.setStatusEffect(sys_eff);
        }

        // key reactions notif
        if (xTaskNotifyWait(0, 0xFFFFFFFF, &notif_bits, 0) == pdTRUE) {
            if (notif_bits & LED_BIT_KEY1_PRESS) _led.reactKey(Led::KeyEvent::ShortR);
            if (notif_bits & LED_BIT_KEY2_PRESS) _led.reactKey(Led::KeyEvent::ShortL);

            if (notif_bits & LED_BIT_PAIR_DONE) _led.reactEvent(Led::SysEventEffect::PairDone);
            if (notif_bits & LED_BIT_PAIR_FAIL) _led.reactEvent(Led::SysEventEffect::PairFail);

        }

        Led::UserEffect usr_eff = _led.getUserEffect();
        if (usr_eff.joystick == LedJoystickEffect::TiltFollowPlain ||
            usr_eff.joystick == LedJoystickEffect::TiltFollowRainbow) {
            if (xQueueReceive(_led_pose_queue, &pose_now, pdMS_TO_TICKS(1)) == pdTRUE) {
                float norm_rx, norm_ry;
                norm_rx = pose_now.x / _cfg.get().joystick_full_scale_mm;
                norm_ry = pose_now.y / _cfg.get().joystick_full_scale_mm;

                _led.reactTilt(norm_rx, norm_ry);
            }
        }

        _led.update();

        vTaskDelayUntil(&last, pdMS_TO_TICKS(tasks::LED_PERIOD_MS));
    }
}

void Sys::hidLoop() {
    TickType_t last = xTaskGetTickCount();
    Motion::Pose pose_now = {};
    uint8_t bat_val = 0;

    for (;;) {
        // sys sets bits and we clear them here
        uint32_t notif_bits = 0;
        if (xTaskNotifyWait(0, 0xFFFFFFFF, &notif_bits, 0) == pdTRUE) {
            for (uint8_t bit = 0; bit < 6; bit++) {
                if (notif_bits & (1u << bit)) _hid.setButton(bit, true);
            }

            if ((notif_bits & HID_BIT_USE_USB) && _hid.getTransType() != HID::TransType::Usb) {
                if (_hid.begin(HID::TransType::Usb)) {
                    BleHid::instance().end();
                    SYS_I("reports now go over usb");
                } else {
                    SYS_E("usb transport not available, staying on ble");
                }
            }
            if ((notif_bits & HID_BIT_USE_BLE) && _hid.getTransType() == HID::TransType::Usb) {
                _hid.end(HID::TransType::Usb);
                _hid.begin(HID::TransType::Ble);
            }
        }

        // battery comes from sys too
        while (xQueueReceive(_hid_bat_queue, &bat_val, 0) == pdTRUE) {
            BleHid::instance().setBattery(bat_val);
        }

        // the gap callback only flags it, the request itself must come from a task
        BleHid::instance().applyFasterLink();

        // tell sys if the host is connected
        const bool connected = BleHid::instance().isConnected();
        if (connected != _hid_connected) {
            _hid_connected = connected;
            SYS_I("hid link %s", connected ? "up" : "down");
            Message msg = {};
            msg.src = Message::Source::Hid;
            msg.event.hid = connected ? tasks::HidEvent::Connected
                                      : tasks::HidEvent::Disconnected;
            post(msg);
        }

        // encryption finishes after the link is up, that is when a host is usable
        const bool encrypted = BleHid::instance().isEncrypted();
        if (encrypted != _hid_encrypted) {
            _hid_encrypted = encrypted;
            if (encrypted) {
                Message msg = {};
                msg.src = Message::Source::Hid;
                msg.event.hid = tasks::HidEvent::Encrypted;
                post(msg);
            }
        }

        // latest pose, never block! when nothing new arrives send the last one
        if (xQueueReceive(_hid_pose_queue, &pose_now, 0) == pdTRUE) {
            const float axis[6] = { pose_now.x,  pose_now.y,  pose_now.z,
                                    pose_now.rx, pose_now.ry, pose_now.rz };
            _hid.setPose(axis);
        }

        // reboot / enter download requested over the config channel
        CfgRW::instance().runPending();

        const bool sent_ok = _hid.sendReport();
        
#if ORBI_DEBUGGING
        {
            const uint32_t tx_now = now_ms();
            if (sent_ok) {
                _hid_tx_ok++;
                if (_hid_tx_last_ms != 0) {
                    const uint32_t gap = tx_now - _hid_tx_last_ms;
                    if (gap > _hid_tx_max_gap_ms) _hid_tx_max_gap_ms = gap;
                }
                _hid_tx_last_ms = tx_now;
            } else {
                _hid_tx_fail++;
            }

            const uint16_t interval_ms = BleHid::instance().getLinkIntervalMs();
            if (interval_ms != _last_link_interval_ms) {
                _last_link_interval_ms = interval_ms;
                if (interval_ms != 0) {
                    SYS_I("link interval now %ums (%u Hz max)",
                          (unsigned)interval_ms, (unsigned)(1000 / interval_ms));
                }
            }

            if ((tx_now - _hid_stats_at_ms) >= 1000) {
                if (_hid_tx_fail != 0 || _hid_tx_max_gap_ms > HID_GAP_WARN_MS) {
                    SYS_W("hid tx trouble: ok %u/s, fail %u/s, max gap %ums, period %ums",
                          (unsigned)_hid_tx_ok, (unsigned)_hid_tx_fail,
                          (unsigned)_hid_tx_max_gap_ms, (unsigned)_hid_period_ms);
                }
                _hid_tx_ok = 0;
                _hid_tx_fail = 0;
                _hid_tx_max_gap_ms = 0;
                _hid_stats_at_ms = tx_now;
            }
        }
#endif

        if (!sent_ok && connected && BleHid::instance().isSubscribed()) {

            static uint32_t last_warn_ms = 0;
            const uint32_t t = now_ms();
            if ((t - last_warn_ms) > 2000) {
                last_warn_ms = t;
                SYS_W("hid send failed while connected");
            }
        }

        // ble follows link interval
        if (_hid.getTransType() == HID::TransType::Usb) {
            _hid_period_ms = tasks::JOY_PERIOD_MS;
        } else {
            const uint16_t interval_ms = BleHid::instance().getLinkIntervalMs();
            _hid_period_ms = (interval_ms == 0)
                             ? tasks::HID_IDLE_PERIOD_MS
                             : (uint32_t)interval_ms + tasks::HID_PERIOD_DELAY_MS;
        }

        vTaskDelayUntil(&last, pdMS_TO_TICKS(_hid_period_ms));
    }
}
