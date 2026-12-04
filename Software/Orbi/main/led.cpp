#include "led.h"
#include "config.h"

#include <cmath>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

#if ORBI_DEBUGGING
static const char *TAG = "led";
#define LED_LOG(fmt, ...) ESP_LOGI(TAG, fmt, ##__VA_ARGS__)
#else
#define LED_LOG(fmt, ...) do {} while (0)
#endif

#if ORBI_DEBUGGING
static const char *status_name(Led::SysStatusEffect e) {
    switch (e) {
        case Led::SysStatusEffect::Off:            return "off";
        case Led::SysStatusEffect::Idle:           return "idle";
        case Led::SysStatusEffect::Pairing:        return "pairing";
        case Led::SysStatusEffect::ReadyUsrEffect: return "ready";
        case Led::SysStatusEffect::Calibrating:    return "calibrating";
        case Led::SysStatusEffect::LowBattery:     return "low battery";
        case Led::SysStatusEffect::Charging:       return "charging";
        case Led::SysStatusEffect::Error:          return "error";
    }
    return "?";
}

static const char *event_name(Led::SysEventEffect e) {
    switch (e) {
        case Led::SysEventEffect::Boot:     return "boot";
        case Led::SysEventEffect::PairDone: return "pair done";
        case Led::SysEventEffect::PairFail: return "pair fail";
    }
    return "?";
}

static const char *joystick_name(Led::UsrEffect::Joystick e) {
    switch (e) {
        case Led::UsrEffect::Joystick::Default:           return "default";
        case Led::UsrEffect::Joystick::BreathePlain:      return "breathe plain";
        case Led::UsrEffect::Joystick::BreatheWave:       return "breathe wave";
        case Led::UsrEffect::Joystick::RainbowPlain:      return "rainbow plain";
        case Led::UsrEffect::Joystick::RainbowSpin:       return "rainbow spin";
        case Led::UsrEffect::Joystick::TiltFollowPlain:   return "tilt follow plain";
        case Led::UsrEffect::Joystick::TiltFollowRainbow: return "tilt follow rainbow";
    }
    return "?";
}

static const char *key_name(Led::KeyEvent e) {
    switch (e) {
        case Led::KeyEvent::None:    return "none";
        case Led::KeyEvent::ShortL:  return "short left";
        case Led::KeyEvent::ShortR:  return "short right";
        case Led::KeyEvent::DoubleL: return "double left";
        case Led::KeyEvent::DoubleR: return "double right";
        case Led::KeyEvent::LongL:   return "long left";
        case Led::KeyEvent::LongR:   return "long right";
    }
    return "?";
}
#endif

static inline uint32_t nowMs() { return (uint32_t)(esp_timer_get_time() / 1000); }

bool Led::begin(uint8_t pin, uint16_t count) {
    _led_count = count;
    _strip = new WS2812(pin, count);
    if (_strip == nullptr) return false;

    if (!_strip->begin()) {
        delete _strip;
        _strip = nullptr;
        return false;
    }
    _strip->setBrightness(_brightness);

    // on board 0603 led
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << CFG_PIN_STATUS_LED;
    io.mode         = GPIO_MODE_OUTPUT;
    io.pull_up_en   = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type    = GPIO_INTR_DISABLE;
    gpio_config(&io);
    _setStatusLed(false);

    return true;
}

void Led::setBrightness(uint8_t percent) {
    _brightness = percent > 100 ? 100 : percent;
    if (_strip) _strip->setBrightness(_brightness);
}

void Led::setSysEffects(SysStatusEffect effect) {
    Effects &e = _effects;
    if (e.sys == effect) return;

    LED_LOG("status: %s -> %s", status_name(e.sys), status_name(effect));
    e.sys = effect;
    e.sys_started = nowMs();

    if (effect == SysStatusEffect::ReadyUsrEffect) {
        e.usr_started = e.sys_started;   // animation starts at its first frame
        e.key_len_ms = 0;
    }
}

void Led::setUsrEffects(const UsrEffect &usr) {
    Effects &e = _effects;
    if (usr.joystick != e.usr.joystick) {
        LED_LOG("joystick effect: %s -> %s", joystick_name(e.usr.joystick), joystick_name(usr.joystick));
        e.usr_started = nowMs();
    }
    e.usr = usr;
}

void Led::setPlainColor(uint8_t r, uint8_t g, uint8_t b) {
    _effects.color_plain[0] = r;
    _effects.color_plain[1] = g;
    _effects.color_plain[2] = b;
}

void Led::reactTilt(float x, float y) {
    _effects.tilt_x = (x > 1.0f) ? 1.0f : ((x < -1.0f) ? -1.0f : x);
    _effects.tilt_y = (y > 1.0f) ? 1.0f : ((y < -1.0f) ? -1.0f : y);
}

void Led::reactEvent(SysEventEffect effect, uint32_t len_ms) {
    LED_LOG("event: %s for %lums", event_name(effect), (unsigned long)len_ms);

    _effects.event            = effect;
    _effects.event_started_ms = nowMs();
    _effects.event_len_ms     = len_ms;
}

void Led::setKeyEffect(bool enabled, uint8_t mask, uint32_t rgb, uint16_t flash_ms) {
    Effects &e = _effects;
    e.key_enabled  = enabled;
    e.key_mask     = mask & 0x03;
    e.color_key[0] = (uint8_t)(rgb >> 16);
    e.color_key[1] = (uint8_t)(rgb >> 8);
    e.color_key[2] = (uint8_t)(rgb);
    e.key_flash_ms = flash_ms; // 0 means "do not flash at all"
}

void Led::reactKey(KeyEvent event) {
    Effects &e = _effects;
    if (!e.key_enabled) return;

    switch (event) {
        case KeyEvent::ShortL:
        case KeyEvent::ShortR:
        case KeyEvent::DoubleL:
        case KeyEvent::DoubleR:
        case KeyEvent::LongL:
        case KeyEvent::LongR:
            e.key_len_ms = e.key_flash_ms;
            break;
        default: return;
    }

    // the mask decides which keys are allowed to flash
    const bool left = (event == KeyEvent::ShortL || event == KeyEvent::LongL || event == KeyEvent::DoubleL);
    if ((left && !(e.key_mask & 0x01)) || (!left && !(e.key_mask & 0x02))) return;

    LED_LOG("key reaction: %s for %lums", key_name(event), (unsigned long)e.key_len_ms);

    e.key_event = event;
    e.key_started_ms = nowMs();
}

void Led::update() {
    if (!_strip) return;

    Effects &e = _effects;
    const uint32_t now = nowMs();

    // a one shot reaction wins over everything else
    if (e.event_len_ms != 0 && (now - e.event_started_ms) >= e.event_len_ms) e.event_len_ms = 0;
    if (e.event_len_ms != 0) {
        _applySysEvent(e.event, now - e.event_started_ms);
    } else if (e.sys != SysStatusEffect::ReadyUsrEffect) {
        _applySysEffect(now - e.sys_started);
    } else {
        if (e.key_len_ms != 0 && (now - e.key_started_ms) >= e.key_len_ms) e.key_len_ms = 0;
        if (e.key_len_ms != 0) _applyKey(now - e.key_started_ms);
        else                   _applyJoystick(now - e.usr_started);
    }
    _strip->refresh();
}

void Led::_fill(uint8_t index, uint8_t r, uint8_t g, uint8_t b) {
    if (index < _led_count) _strip->setColor(index, r, g, b);
}

void Led::_fillAll(uint8_t r, uint8_t g, uint8_t b) {
    for (uint16_t i = 0; i < _led_count; i++) _fill(i, r, g, b);
}

void Led::_setStatusLed(bool on) {
    gpio_set_level((gpio_num_t)CFG_PIN_STATUS_LED, on ? 0 : 1);
}

/*** Tools *********************************************************************/

void Led::_hsv(uint8_t h, uint8_t s, uint8_t v, uint8_t &r, uint8_t &g, uint8_t &b) {
    if (s == 0) { r = g = b = v; return; }

    uint8_t region = h / 43;
    uint8_t rem    = (uint8_t)((h - region * 43) * 6);
    uint8_t p = (uint8_t)((v * (255 - s)) >> 8);
    uint8_t q = (uint8_t)((v * (255 - ((s * rem) >> 8))) >> 8);
    uint8_t t = (uint8_t)((v * (255 - ((s * (255 - rem)) >> 8))) >> 8);

    switch (region) {
        case 0:  r = v; g = t; b = p; break;
        case 1:  r = q; g = v; b = p; break;
        case 2:  r = p; g = v; b = t; break;
        case 3:  r = p; g = q; b = v; break;
        case 4:  r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
}

inline float Led::_breath(uint32_t now_sub_start_ms, uint32_t period_ms) {
    const float phase = (float)(now_sub_start_ms % period_ms) / (float)period_ms;
    return 0.5f - 0.5f * cosf(phase * 2 * M_PI);   // 0 ... 1 ... 0 cosine
}

inline bool Led::_blink(uint32_t now_sub_start_ms, uint32_t period_ms, uint32_t on_ms) {
    return (now_sub_start_ms % period_ms) < on_ms;
}

inline uint8_t Led::_scale8(uint8_t original, float multiplier) {
    float out = (float)original * multiplier;
    if (out < 0.0f) return 0;
    if (out > 255.0f) return 255;
    return (uint8_t)out;
}

/*******************************************************************************/

/*** Effects Appliers **********************************************************/

void Led::_applySysEvent(SysEventEffect effect, uint32_t now_sub_start_ms) {
    switch (effect) {
        case SysEventEffect::Boot: {
            // one rainbow sweep that fades out, drawn as an event so a state
            // change during startup cannot cut it short
            constexpr uint32_t SWEEP_MS = 1200;
            if (now_sub_start_ms >= SWEEP_MS) { _fillAll(0, 0, 0); return; }

            const float k = 1.0f - (float)now_sub_start_ms / SWEEP_MS;
            for (uint16_t i = 0; i < _led_count; i++) {
                const uint8_t h = (uint8_t)((uint32_t)i * 255 / _led_count + now_sub_start_ms / 3);
                uint8_t r, g, b;
                _hsv(h, 255, _scale8(200, k), r, g, b);
                _fill(i, r, g, b);
            }
            return;
        }

        case SysEventEffect::PairDone: {
            // two short flashes
            const bool on = (now_sub_start_ms < 120) || (now_sub_start_ms > 260 && now_sub_start_ms < 380);
            _fillAll(on ? SYS_EVENT_EFF_PAIRDONE[0] : 0,
                     on ? SYS_EVENT_EFF_PAIRDONE[1] : 0,
                     on ? SYS_EVENT_EFF_PAIRDONE[2] : 0);
            return;
        }

        case SysEventEffect::PairFail: {
            // three short flashes, the window length caps it anyway
            const bool on = _blink(now_sub_start_ms, 260, 130);
            _fillAll(on ? SYS_EVENT_EFF_PAIRFAIL[0] : 0,
                     on ? SYS_EVENT_EFF_PAIRFAIL[1] : 0,
                     on ? SYS_EVENT_EFF_PAIRFAIL[2] : 0);
            return;
        }
    }
}

void Led::_applySysEffect(uint32_t now_sub_start_ms) {
    const Effects &e = _effects;

    switch (e.sys) {
        case SysStatusEffect::Off:
            _fillAll(0, 0, 0);
            return;

        case SysStatusEffect::Idle: {
            // barely alive: breathing in the user colour
            const float k = 0.05f + 0.12f * _breath(now_sub_start_ms, 3200);
            const uint8_t *c = e.color_plain;
            _fillAll(_scale8(c[0], k), _scale8(c[1], k), _scale8(c[2], k));
            return;
        }

        case SysStatusEffect::ReadyUsrEffect: {
            // the joystick effects own the strip in this state, this is only a
            // fallback for a first frame
            _fillAll(e.color_plain[0], e.color_plain[1], e.color_plain[2]);
            return;
        }

        case SysStatusEffect::Calibrating: {
            // blue blink, tells "do not touch"
            const bool on = _blink(now_sub_start_ms, 600, 300);
            _fillAll(on ? SYS_STATUS_EFF_CALIBRATING[0] : 0,
                     on ? SYS_STATUS_EFF_CALIBRATING[1] : 0,
                     on ? SYS_STATUS_EFF_CALIBRATING[2] : 0);
            return;
        }

        case SysStatusEffect::LowBattery: {
            // amber pulse
            const float k = 0.15f + 0.85f * _breath(now_sub_start_ms, 1200);
            _fillAll(_scale8(SYS_STATUS_EFF_LOWBATTERY[0], k),
                     _scale8(SYS_STATUS_EFF_LOWBATTERY[1], k),
                     _scale8(SYS_STATUS_EFF_LOWBATTERY[2], k));
            return;
        }

        case SysStatusEffect::Charging: {
            // green breathing
            const float k = 0.10f + 0.60f * _breath(now_sub_start_ms, 2500);
            _fillAll(_scale8(SYS_STATUS_EFF_CHARGING[0], k),
                     _scale8(SYS_STATUS_EFF_CHARGING[1], k),
                     _scale8(SYS_STATUS_EFF_CHARGING[2], k));
            return;
        }

        case SysStatusEffect::Pairing: {
            // slow blue blink while advertising
            const bool on = _blink(now_sub_start_ms, 800, 400);
            _fillAll(on ? SYS_STATUS_EFF_PAIRING[0] : 0,
                     on ? SYS_STATUS_EFF_PAIRING[1] : 0,
                     on ? SYS_STATUS_EFF_PAIRING[2] : 0);
            return;
        }

        case SysStatusEffect::Error: {
            // red fast blink
            const bool on = _blink(now_sub_start_ms, 160, 80);
            _fillAll(on ? SYS_STATUS_EFF_ERROR[0] : 0,
                     on ? SYS_STATUS_EFF_ERROR[1] : 0,
                     on ? SYS_STATUS_EFF_ERROR[2] : 0);
            return;
        }
    }
}

void Led::_applyJoystick(uint32_t t) {
    const Effects &e = _effects;
    const uint8_t *c = e.color_plain;

    float mag = sqrtf(e.tilt_x * e.tilt_x + e.tilt_y * e.tilt_y);
    if (mag > 1.0f) mag = 1.0f;

    switch (e.usr.joystick) {
        case UsrEffect::Joystick::Default:
            _fillAll(c[0], c[1], c[2]);
            return;

        case UsrEffect::Joystick::BreathePlain: {
            const float k = 0.10f + 0.90f * _breath(t, 3000);
            _fillAll(_scale8(c[0], k), _scale8(c[1], k), _scale8(c[2], k));
            return;
        }

        case UsrEffect::Joystick::BreatheWave: {
            // one bright lobe runs around the strip every 2s
            const float spin = (float)(t % 2000) / 2000.0f;
            for (uint16_t i = 0; i < _led_count; i++) {
                const float ph = (float)i / (float)_led_count - spin;
                const float k = 0.15f + 0.85f * (0.5f + 0.5f * cosf(ph * 6.2831853f));
                _fill(i, _scale8(c[0], k), _scale8(c[1], k), _scale8(c[2], k));
            }
            return;
        }

        case UsrEffect::Joystick::RainbowPlain: {
            for (uint16_t i = 0; i < _led_count; i++) {
                uint8_t r, g, b;
                _hsv((uint8_t)((uint32_t)i * 255 / _led_count), 255, 180, r, g, b);
                _fill(i, r, g, b);
            }
            return;
        }

        case UsrEffect::Joystick::RainbowSpin: {
            for (uint16_t i = 0; i < _led_count; i++) {
                uint8_t r, g, b;
                _hsv((uint8_t)((uint32_t)i * 255 / _led_count + t / 8), 255, 180, r, g, b);
                _fill(i, r, g, b);
            }
            return;
        }

        case UsrEffect::Joystick::TiltFollowPlain: {
            // brightness follows how far the stick is pushed
            const float k = 0.10f + 0.90f * mag;
            _fillAll(_scale8(c[0], k), _scale8(c[1], k), _scale8(c[2], k));
            return;
        }

        case UsrEffect::Joystick::TiltFollowRainbow: {
            // hue follows the direction of the tilt, brightness its length
            const float ang = atan2f(e.tilt_y, e.tilt_x);            // -pi .. pi
            const uint8_t base = (uint8_t)((ang + 3.1415927f) * 40.6f);
            const uint8_t v = _scale8(180, 0.15f + 0.85f * mag);
            for (uint16_t i = 0; i < _led_count; i++) {
                uint8_t r, g, b;
                _hsv((uint8_t)(base + (uint32_t)i * 255 / _led_count), 255, v, r, g, b);
                _fill(i, r, g, b);
            }
            return;
        }
    }
}

void Led::_applyKey(uint32_t elapsed) {
    const Effects &e = _effects;
    if (e.key_len_ms == 0) return;

    // fade out over the reaction time
    const float k = 1.0f - (float)elapsed / (float)e.key_len_ms;

    // the ring has 10 leds on a 12 hour dial, 12 and 6 o'clock are empty:
    // index 0..4 sits at 1..5 o'clock (right), index 5..9 at 7..11 (left)
    const bool left = (e.key_event == KeyEvent::ShortL || e.key_event == KeyEvent::LongL ||
                       e.key_event == KeyEvent::DoubleL);

    const uint16_t half = _led_count / 2;
    const uint16_t from = left ? half : 0;
    const uint16_t to   = left ? _led_count : half;

    const uint8_t r = _scale8(e.color_key[0], k);
    const uint8_t g = _scale8(e.color_key[1], k);
    const uint8_t b = _scale8(e.color_key[2], k);

    for (uint16_t i = from; i < to; i++) _fill(i, r, g, b);
}

/*******************************************************************************/
