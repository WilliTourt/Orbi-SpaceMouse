#include "sys.h"

#include <cmath>

#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "sys";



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

Sys& Sys::instance() {
    static Sys s;
    return s;
}

bool Sys::start() {

    // 1. config first, everything else reads it
    if (!_cfg.begin()) {
        SYS_W("config: defaults in use, nothing loaded from nvs");
    } else {
        SYS_I("config: ok");
    }

    // 2. lights
    if (!_led.begin(CFG_PIN_WS2812, CFG_WS2812_COUNT)) SYS_E("led: begin failed");
    else                                                  SYS_I("led: ok (%u leds)", CFG_WS2812_COUNT);
    _led.setBrightness(_cfg.get().led_brightness);
    _led.setSysEffects(Led::SysEffect::Boot);

    // 3. power, so the rails and charging are known good
    if (!_pwr.begin()) SYS_E("pwr: begin failed");
    else               SYS_I("pwr: ok, bat %umV %u%% usb=%d",
                            _pwr.getMillivolts(), _pwr.getPercent(), (int)_pwr.isUsbIn());

    // 4. keys
    if (!_key1.begin()) SYS_E("key1: begin failed");
    if (!_key2.begin()) SYS_E("key2: begin failed");
    SYS_I("keys: done");

    // 5. calibrate right away, the stick is at rest on boot. (TODO: or detecting still state?)
    _enterState(State::SelfTest); // TODO: difference light between selftest and boot? 
    if (!_joy.begin()) {
        SYS_E("joy: sensor init failed");
        _enterState(State::Fault);
    } else {
        SYS_I("joy: sensors ok");
        _enterState(State::Calibrating);
        if (_joy.calibrate()) {
            SYS_I("joy: calibrated");
            if (!_cfg.get().calib_calibrated) {
                _cfg.get().calib_calibrated = true;
                _cfg.save();
            }
            _enterState(State::Running);
        } else {
            SYS_E("joy: calibration failed");
            _enterState(State::Fault);
        }
    }

    // 6. host link   TODO: how about cheking wire connection to decide transtype
    if (!_hid.begin(_cfg.get().hid_transport == 2 ? HID::TransType::Usb : HID::TransType::Ble)) {
        SYS_E("hid: begin failed, transport=%u", (unsigned)_cfg.get().hid_transport);
    } else {
        SYS_I("hid: started, waiting for advertisement to begin");
    }

    _sys_event_queue  = xQueueCreate(16, sizeof(Message));
    _hid_pose_queue   = xQueueCreate( 1, sizeof(Motion::Pose)); 
    _led_pose_queue   = xQueueCreate( 1, sizeof(Motion::Pose)); 
    _hid_bat_queue    = xQueueCreate( 4, sizeof(uint8_t));
    _led_syseff_queue = xQueueCreate( 1, sizeof(Led::SysEffect));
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
    SYS_I("boot done, %d state", (int)_state);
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

    SYS_I("state %d -> %d", (int)_state, (int)s);

    _state = s;

    Led::SysEffect effect = Led::SysEffect::Boot;
    switch (s) {
        case State::Boot:        effect = Led::SysEffect::Boot;           break;
        case State::SelfTest:    effect = Led::SysEffect::Boot;           break;
        case State::Calibrating: effect = Led::SysEffect::Calibrating;    break;
        case State::Running:     effect = Led::SysEffect::ReadyUsrEffect; break;
        case State::Idle:        effect = Led::SysEffect::Idle;           break;
        case State::Fault:       effect = Led::SysEffect::Error;          break;
    }

    // Before the led task exists the object belongs to nobody, safe to touch.
    // Afterwards it is owned by ledLoop, so hand the request over instead.
    if (_led_task == nullptr) {
        _led.setSysEffects(effect);
    } else {
        xQueueOverwrite(_led_syseff_queue, &effect);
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





void Sys::sysLoop() {
    Message msg = {};

    for (;;) {
        if (xQueueReceive(_sys_event_queue, &msg, pdMS_TO_TICKS(100)) == pdTRUE) {
            switch (msg.src) {
                case Message::Source::Hid: {
                    switch (msg.event.hid) {
                        case tasks::HidEvent::Connected:
                            SYS_I("host connected");
                            if (_state != State::Running) _enterState(State::Running);
                            break;

                        case tasks::HidEvent::Disconnected:
                            SYS_I("host disconnected");
                            if (_state == State::Running) _enterState(State::Idle);
                            break;

                        case tasks::HidEvent::TransChangedToUSB:
                        case tasks::HidEvent::TransChangedToBLE:
                            // transport switch is handled by the hid task itself
                            // TODO?
                            break;
                        
                        default: break;
                    }
                    break;
                }

                case Message::Source::Joystick: {
                    switch (msg.event.joy) {
                        case tasks::JoystickEvent::Active:
                            SYS_I("joy active");
                            break;

                        case tasks::JoystickEvent::Idle:
                            SYS_I("joy idle");
                            break;

                        default: break;
                    }
                    break;
                }

                case Message::Source::Key: {
                    SYS_I("key event %d", (int)msg.event.key);
                    // hid button bits: 0..2 = key1 click/double/long, 3..5 = key2
                    switch (msg.event.key) {
                        case tasks::KeyEvent::Key1_Click:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY1_SHORT, eSetBits);
                            if (_led_task) xTaskNotify(_led_task, LED_BIT_KEY1_SHORT, eSetBits);
                            break;

                        case tasks::KeyEvent::Key1_Double:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY1_DOUBLE, eSetBits);
                            if (_led_task) xTaskNotify(_led_task, LED_BIT_KEY1_DOUBLE, eSetBits);
                            break;

                        case tasks::KeyEvent::Key1_Long:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY1_LONG, eSetBits);
                            if (_led_task) xTaskNotify(_led_task, LED_BIT_KEY1_LONG, eSetBits);
                            break;

                        case tasks::KeyEvent::Key2_Click:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY2_SHORT, eSetBits);
                            if (_led_task) xTaskNotify(_led_task, LED_BIT_KEY2_SHORT, eSetBits);
                            break;

                        case tasks::KeyEvent::Key2_Double:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY2_DOUBLE, eSetBits);
                            if (_led_task) xTaskNotify(_led_task, LED_BIT_KEY2_DOUBLE, eSetBits);
                            break;

                        case tasks::KeyEvent::Key2_Long:
                            if (_hid_task) xTaskNotify(_hid_task, HID_BIT_KEY2_LONG, eSetBits);
                            if (_led_task) xTaskNotify(_led_task, LED_BIT_KEY2_LONG, eSetBits);
                            break;

                        default: break;
                    }
                    break;
                }
            }
        }

        // other slow things (PWR, ...)
        const uint32_t now = now_ms();
        if ((now - _last_pwr_ms) >= 1000) {
            _last_pwr_ms = now;

            if (_pwr.update()) {
                const uint8_t bat_percent = _pwr.getPercent();
                if (bat_percent != _last_bat_percent) {
                    SYS_I("bat %u%% (%umV) charging=%d usb=%d",
                          bat_percent, _pwr.getMillivolts(),
                          (int)_pwr.isCharging(), (int)_pwr.isUsbIn());
                    _last_bat_percent = bat_percent;
                    xQueueSend(_hid_bat_queue, &bat_percent, 0);
                }

                if (_pwr.getEvents().low_battery && _led_task) {
                    SYS_W("battery low");
                    const Led::SysEffect low = Led::SysEffect::LowBattery;
                    xQueueOverwrite(_led_syseff_queue, &low);
                }
                if (_pwr.getEvents().usb_plugged || _pwr.getEvents().usb_unplugged) {
                    _last_usb = _pwr.isUsbIn();
                    SYS_I("usb %s", _last_usb ? "plugged" : "removed");
                }
                _pwr.clearEvents();
            }
        }
    }
}

void Sys::keyLoop() {
    TickType_t last = xTaskGetTickCount();
    Key *keys[2] = { &_key1, &_key2 };
    Message msg = {};

    typedef tasks::KeyEvent tskKeyEvent;

    for (;;) {
        for (int i = 0; i < 2; i++) {
            keys[i]->update();

            msg.src = Message::Source::Key;
            if      (keys[i]->isSingleClicked()) { msg.event.key = (i ? tskKeyEvent::Key2_Click  : tskKeyEvent::Key1_Click);  }
            else if (keys[i]->isDoubleClicked()) { msg.event.key = (i ? tskKeyEvent::Key2_Double : tskKeyEvent::Key1_Double); }
            else if (keys[i]->isLongPressed())   { msg.event.key = (i ? tskKeyEvent::Key2_Long   : tskKeyEvent::Key1_Long);   }
            else { msg.event.key = tskKeyEvent::None; }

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
    uint32_t quiet_ticks = JOY_IDLE_TICKS; // start as idle
    uint32_t loud_ticks  = 0;
    uint32_t peak_window = 0;
    float    peak_mm     = 0.0f;
    float    peak_rad    = 0.0f;

    typedef tasks::JoystickEvent tskJoyEvent;

    for (;;) {
        // sys asked for a recalibration
        if (ulTaskNotifyTake(pdTRUE, 0) > 0) {
            _joy.calibrate();   // TODO: report the result back to sys
        }

        _joy.update();
        pose_now = _joy.getPose();

        if (xQueueOverwrite(_hid_pose_queue, &pose_now) == pdPASS) {
            // TODO
        } 

        if (xQueueOverwrite(_led_pose_queue, &pose_now) == pdPASS) {
            // TODO
        }

        const float abs_x  = fabsf(pose_now.x),  abs_y  = fabsf(pose_now.y),  abs_z  = fabsf(pose_now.z);
        const float abs_rx = fabsf(pose_now.rx), abs_ry = fabsf(pose_now.ry), abs_rz = fabsf(pose_now.rz);

        // two thresholds: it takes JOYSTICK_ACTIVE_* to become active and it
        // keeps active until it drops below JOYSTICK_IDLE_*, that gap is the
        // hysteresis that stops table vibration from toggling it
        const bool above_active = (abs_x > JOYSTICK_ACTIVE_THRESHOLD_MM || abs_y > JOYSTICK_ACTIVE_THRESHOLD_MM ||
                                   abs_z > JOYSTICK_ACTIVE_THRESHOLD_MM || abs_rx > JOYSTICK_ACTIVE_THRESHOLD_RAD ||
                                   abs_ry > JOYSTICK_ACTIVE_THRESHOLD_RAD || abs_rz > JOYSTICK_ACTIVE_THRESHOLD_RAD);
        const bool above_idle   = (abs_x > JOYSTICK_IDLE_THRESHOLD_MM || abs_y > JOYSTICK_IDLE_THRESHOLD_MM ||
                                   abs_z > JOYSTICK_IDLE_THRESHOLD_MM || abs_rx > JOYSTICK_IDLE_THRESHOLD_RAD ||
                                   abs_ry > JOYSTICK_IDLE_THRESHOLD_RAD || abs_rz > JOYSTICK_IDLE_THRESHOLD_RAD);

        bool decided = active;
        if (active) {
            // leaving: the stick has to stay quiet for a while
            if (above_idle) {
                quiet_ticks = 0;
            } else if (quiet_ticks < JOY_IDLE_TICKS) {
                quiet_ticks++;
            }
            if (quiet_ticks >= JOY_IDLE_TICKS) decided = false;
        } else {
            // entering: needs a few samples in a row, one spike is not enough
            if (above_active) {
                if (loud_ticks < JOY_ACTIVE_TICKS) loud_ticks++;
            } else {
                loud_ticks = 0;
            }
            if (loud_ticks >= JOY_ACTIVE_TICKS) decided = true;
        }

        // tuning aid: peak seen in the last window, shake the table and read it
        if (abs_x > peak_mm || abs_y > peak_mm || abs_z > peak_mm) {
            peak_mm = fmaxf(peak_mm, fmaxf(abs_x, fmaxf(abs_y, abs_z)));
        }
        if (abs_rx > peak_rad || abs_ry > peak_rad || abs_rz > peak_rad) {
            peak_rad = fmaxf(peak_rad, fmaxf(abs_rx, fmaxf(abs_ry, abs_rz)));
        }
        if ((uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS) - peak_window > 2000) {
            SYS_I("joy peak mm=%.3f rad=%.4f", peak_mm, peak_rad);
            peak_window = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
            peak_mm = 0.0f;
            peak_rad = 0.0f;
        }

        msg.src = Message::Source::Joystick;
        msg.event.joy = decided ? tskJoyEvent::Active : tskJoyEvent::Idle;
        if (decided != active) {
            active = decided;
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

    typedef Led::UsrEffect::Joystick LedJoystickEffect;

    for (;;) {
        // effect changes queue
        Led::SysEffect sys_eff = _led.getSysEffects();
        if (xQueueReceive(_led_syseff_queue, &sys_eff, 0) == pdTRUE) {
            _led.setSysEffects(sys_eff);
        }

        // key reactions notif
        if (xTaskNotifyWait(0, 0xFFFFFFFF, &notif_bits, 0) == pdTRUE) {
            if (notif_bits & LED_BIT_KEY1_SHORT)  _led.reactKey(Led::KeyEvent::ShortR);
            if (notif_bits & LED_BIT_KEY1_DOUBLE) _led.reactKey(Led::KeyEvent::DoubleR);
            if (notif_bits & LED_BIT_KEY1_LONG)   _led.reactKey(Led::KeyEvent::LongR);
            if (notif_bits & LED_BIT_KEY2_SHORT)  _led.reactKey(Led::KeyEvent::ShortL);
            if (notif_bits & LED_BIT_KEY2_DOUBLE) _led.reactKey(Led::KeyEvent::DoubleL);
            if (notif_bits & LED_BIT_KEY2_LONG)   _led.reactKey(Led::KeyEvent::LongL);
            // TODO: bits OR operation in reactKey?
        }

        Led::UsrEffect usr_eff = _led.getUsrEffects();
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
        uint32_t btn_bits = 0;
        if (xTaskNotifyWait(0, 0xFFFFFFFF, &btn_bits, 0) == pdTRUE) {
            for (uint8_t bit = 0; bit < 6; bit++) {
                if (btn_bits & (1u << bit)) _hid.setButton(bit, true);
            }
        }

        // battery comes from sys too
        while (xQueueReceive(_hid_bat_queue, &bat_val, 0) == pdTRUE) {
            _hid.setBattery(bat_val);
        }

        // tell sys if the host is connected
        const bool connected = _hid.isConnected();
        if (connected != _hid_connected) {
            _hid_connected = connected;
            SYS_I("hid link %s", connected ? "up" : "down");
            Message msg = {};
            msg.src = Message::Source::Hid;
            msg.event.hid = connected ? tasks::HidEvent::Connected
                                      : tasks::HidEvent::Disconnected;
            post(msg);
        }

        // latest pose, never block! when nothing new arrives send the last one
        if (xQueueReceive(_hid_pose_queue, &pose_now, 0) == pdTRUE) {
            const float axis[6] = { pose_now.x,  pose_now.y,  pose_now.z,
                                    pose_now.rx, pose_now.ry, pose_now.rz };
            _hid.setPose(axis);
        }

        if (!_hid.send() && connected) {
            // only complain when a host is attached yet the report did not go out
            static uint32_t last_warn_ms = 0;
            const uint32_t t = now_ms();
            if ((t - last_warn_ms) > 2000) {
                last_warn_ms = t;
                SYS_W("hid send failed while connected");
            }
        }

        vTaskDelayUntil(&last, pdMS_TO_TICKS(tasks::HID_PERIOD_MS));
    }
}
