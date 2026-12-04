#include "led.h"
#include "config.h"

#include <cmath>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

#if ORBI_DEBUGGING
static const char *TAG = "LED";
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

static const char *joystick_name(Led::UserEffect::Joystick e) {
    switch (e) {
        case Led::UserEffect::Joystick::Default:           return "default";
        case Led::UserEffect::Joystick::BreathePlain:      return "breathe plain";
        case Led::UserEffect::Joystick::BreatheWave:       return "breathe wave";
        case Led::UserEffect::Joystick::RainbowPlain:      return "rainbow plain";
        case Led::UserEffect::Joystick::RainbowSpin:       return "rainbow rotation_phase";
        case Led::UserEffect::Joystick::TiltFollowPlain:   return "tilt follow plain";
        case Led::UserEffect::Joystick::TiltFollowRainbow: return "tilt follow rainbow";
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

bool Led::begin(uint8_t pin, uint16_t led_cnt) {
    _led_count = led_cnt;
    _strip = new WS2812(pin, led_cnt);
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
    _setBuiltinLed(false);

    return true;
}

void Led::setBrightness(uint8_t percent) {
    _brightness = percent > 100 ? 100 : percent;
    if (_strip) _strip->setBrightness(_brightness);
}

void Led::setGamma(float gamma) {
    if (_strip) _strip->setGamma(gamma);
}

void Led::setWhiteBalance(uint8_t r, uint8_t g, uint8_t b) {
    if (_strip) _strip->setWhiteBalance(r, g, b);
}

void Led::setStatusEffect(SysStatusEffect effect) {
    Effects &e = _effects;
    if (e.status_effect == effect) return;

    LED_LOG("status: %s -> %s", status_name(e.status_effect), status_name(effect));
    e.status_effect = effect;
    e.status_started_ms = nowMs();

    if (effect == SysStatusEffect::ReadyUsrEffect) {
        e.user_started_ms = e.status_started_ms;   // animation starts at its first frame
        e.key_flash_duration_ms = 0;
    }
}

void Led::setUserEffect(const UserEffect &user_effect) {
    Effects &e = _effects;
    if (user_effect.joystick != e.user_effect.joystick) {
        LED_LOG("joystick effect: %s -> %s", joystick_name(e.user_effect.joystick), joystick_name(user_effect.joystick));
        e.user_started_ms = nowMs();
    }
    e.user_effect = user_effect;
}

void Led::setPlainColor(uint8_t r, uint8_t g, uint8_t b) {
    _effects.color_plain[0] = r;
    _effects.color_plain[1] = g;
    _effects.color_plain[2] = b;
}

void Led::reactTilt(float x, float y) {
    _effects.tilt_x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
    _effects.tilt_y = y > 1.0f ? 1.0f : (y < -1.0f ? -1.0f : y);
}

void Led::reactEvent(SysEventEffect effect, uint32_t duration_ms) {
    LED_LOG("event: %s for %lums", event_name(effect), (unsigned long)duration_ms);

    _effects.event_effect      = effect;
    _effects.event_started_ms  = nowMs();
    _effects.event_duration_ms = duration_ms;
}

void Led::setKeyFlash(bool enabled, uint8_t key_mask, uint32_t color_rgb, uint16_t duration_ms) {
    Effects &e = _effects;
    e.key_flash_enabled  = enabled;
    e.key_flash_mask     = key_mask & 0x03;
    e.key_flash_color[0] = (uint8_t)(color_rgb >> 16);
    e.key_flash_color[1] = (uint8_t)(color_rgb >> 8);
    e.key_flash_color[2] = (uint8_t)(color_rgb);
    e.key_flash_configured_ms = duration_ms; // 0 means no flashing
}

void Led::reactKey(KeyEvent event) {
    Effects &e = _effects;
    if (!e.key_flash_enabled) return;

    switch (event) {
        case KeyEvent::ShortL:
        case KeyEvent::ShortR:
        case KeyEvent::DoubleL:
        case KeyEvent::DoubleR:
        case KeyEvent::LongL:
        case KeyEvent::LongR:
            e.key_flash_duration_ms = e.key_flash_configured_ms;
            break;
        default: return;
    }

    // the mask decides which keys are allowed to flash
    const bool is_left_key = (event == KeyEvent::ShortL || event == KeyEvent::LongL || event == KeyEvent::DoubleL);
    if ((is_left_key && !(e.key_flash_mask & 0x01)) ||
        (!is_left_key && !(e.key_flash_mask & 0x02))) return;

    LED_LOG("key reaction: %s for %lums", key_name(event), (unsigned long)e.key_flash_duration_ms);

    e.key_flash_event = event;
    e.key_flash_started_ms = nowMs();
}

void Led::update() {
    if (!_strip) return;

    Effects &e = _effects;
    const uint32_t now = nowMs();

    // a one shot reaction wins over everything else
    if (e.event_duration_ms != 0 && (now - e.event_started_ms) >= e.event_duration_ms) e.event_duration_ms = 0;
    if (e.event_duration_ms != 0) {
        _renderEventEffect(e.event_effect, now - e.event_started_ms);
    } else if (e.status_effect != SysStatusEffect::ReadyUsrEffect) {
        _renderStatusEffect(now - e.status_started_ms);
    } else {
        if (e.key_flash_duration_ms != 0 && (now - e.key_flash_started_ms) >= e.key_flash_duration_ms) e.key_flash_duration_ms = 0;
        if (e.key_flash_duration_ms != 0) _renderKeyFlash(now - e.key_flash_started_ms);
        else                   _renderJoystickEffect(now - e.user_started_ms);
    }
    _strip->refresh();
}

void Led::_fill(uint8_t index, uint8_t r, uint8_t g, uint8_t b) {
    if (index < _led_count) _strip->setColor(index, r, g, b);
}

void Led::_fillAll(uint8_t r, uint8_t g, uint8_t b) {
    for (uint16_t i = 0; i < _led_count; i++) _fill(i, r, g, b);
}

void Led::_setBuiltinLed(bool is_lit) {
    gpio_set_level((gpio_num_t)CFG_PIN_STATUS_LED, is_lit ? 0 : 1);
}

/*** Tools *********************************************************************/

void Led::_hsvToRgb(uint8_t h, uint8_t s, uint8_t v, uint8_t &r, uint8_t &g, uint8_t &b) {
    if (s == 0) { r = g = b = v; return; }

    const uint8_t sector           = h / 43;
    const uint8_t sector_remainder = (uint8_t)((h - sector * 43) * 6);
    const uint8_t lowest           = (uint8_t)((v * (255 - s)) >> 8);
    const uint8_t falling          = (uint8_t)((v * (255 - ((s * sector_remainder) >> 8))) >> 8);
    const uint8_t rising           = (uint8_t)((v * (255 - ((s * (255 - sector_remainder)) >> 8))) >> 8);

    switch (sector) {
        case 0:  r = v; g = rising;  b = lowest;  break;
        case 1:  r = falling; g = v; b = lowest;  break;
        case 2:  r = lowest; g = v;  b = rising;  break;
        case 3:  r = lowest; g = falling; b = v;  break;
        case 4:  r = rising; g = lowest;  b = v;  break;
        default: r = v;  g = lowest;  b = falling; break;
    }
}

inline float Led::_breath(uint32_t elapsed_ms, uint32_t period_ms) {
    const float phase = (float)(elapsed_ms % period_ms) / (float)period_ms;
    return 0.5f - 0.5f * cosf(phase * 2 * M_PI);   // 0 ... 1 ... 0 cosine
}

inline bool Led::_blink(uint32_t elapsed_ms, uint32_t period_ms, uint32_t on_duration_ms) {
    return (elapsed_ms % period_ms) < on_duration_ms;
}

inline uint8_t Led::_scale8(uint8_t original, float multiplier) {
    float out = (float)original * multiplier;
    if (out < 0.0f) return 0;
    if (out > 255.0f) return 255;
    return (uint8_t)out;
}

/*******************************************************************************/

/*** Effects Appliers **********************************************************/

void Led::_renderEventEffect(SysEventEffect effect, uint32_t elapsed_ms) {
    switch (effect) {
        case SysEventEffect::Boot: { // TODO
            // one rainbow sweep that fades out, drawn as an event so a state
            // change during startup cannot cut it short
            if (elapsed_ms >= STATUS_EFFECT_BOOT_SWEEP_MS) { _fillAll(0, 0, 0); return; }

            const float scale = 1.0f - (float)elapsed_ms / STATUS_EFFECT_BOOT_SWEEP_MS;
            for (uint16_t i = 0; i < _led_count; i++) {
                const uint8_t hue = (uint8_t)((uint32_t)i * 255 / _led_count +
                                              elapsed_ms / STATUS_EFFECT_BOOT_HUE_STEP_MS);
                uint8_t r, g, b;
                _hsvToRgb(hue, 255, _scale8(STATUS_EFFECT_BOOT_SWEEP_VALUE, scale), r, g, b);
                _fill(i, r, g, b);
            }
            return;
        }

        case SysEventEffect::PairDone: {
            // two short flashes
            const bool is_lit = (elapsed_ms < EVENT_EFFECT_PAIRDONE_FIRST_MS) ||
                                (elapsed_ms > EVENT_EFFECT_PAIRDONE_SECOND_FROM_MS &&
                                 elapsed_ms < EVENT_EFFECT_PAIRDONE_SECOND_TO_MS);
            _fillAll(is_lit ? EVENT_EFFECT_PAIRDONE[0] : 0,
                     is_lit ? EVENT_EFFECT_PAIRDONE[1] : 0,
                     is_lit ? EVENT_EFFECT_PAIRDONE[2] : 0);
            return;
        }

        case SysEventEffect::PairFail: {
            // three short flashes, the window length caps it anyway
            const bool is_lit = _blink(elapsed_ms, EVENT_EFFECT_PAIRFAIL_PERIOD_MS, EVENT_EFFECT_PAIRFAIL_ON_MS);
            _fillAll(is_lit ? EVENT_EFFECT_PAIRFAIL[0] : 0,
                     is_lit ? EVENT_EFFECT_PAIRFAIL[1] : 0,
                     is_lit ? EVENT_EFFECT_PAIRFAIL[2] : 0);
            return;
        }
    }
}

void Led::_renderStatusEffect(uint32_t elapsed_ms) {
    const Effects &e = _effects;

    switch (e.status_effect) {
        case SysStatusEffect::Off:
            _fillAll(0, 0, 0);
            return;

        case SysStatusEffect::Idle: {
            // barely alive: breathing in the user colour
            const float scale = STATUS_EFFECT_IDLE_MIN_SCALE +
                                STATUS_EFFECT_IDLE_RANGE_SCALE * _breath(elapsed_ms, STATUS_EFFECT_IDLE_PERIOD_MS);
            const uint8_t *plain_color = e.color_plain;
            _fillAll(_scale8(plain_color[0], scale), _scale8(plain_color[1], scale), _scale8(plain_color[2], scale));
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
            const bool is_lit = _blink(elapsed_ms, STATUS_EFFECT_CALIBRATING_PERIOD_MS, STATUS_EFFECT_CALIBRATING_ON_MS);
            _fillAll(is_lit ? STATUS_EFFECT_CALIBRATING[0] : 0,
                     is_lit ? STATUS_EFFECT_CALIBRATING[1] : 0,
                     is_lit ? STATUS_EFFECT_CALIBRATING[2] : 0);
            return;
        }

        case SysStatusEffect::LowBattery: {
            // amber pulse
            const float scale = STATUS_EFFECT_LOWBATTERY_MIN_SCALE +
                                STATUS_EFFECT_LOWBATTERY_RANGE_SCALE * _breath(elapsed_ms, STATUS_EFFECT_LOWBATTERY_PERIOD_MS);
            _fillAll(_scale8(STATUS_EFFECT_LOWBATTERY[0], scale),
                     _scale8(STATUS_EFFECT_LOWBATTERY[1], scale),
                     _scale8(STATUS_EFFECT_LOWBATTERY[2], scale));
            return;
        }

        case SysStatusEffect::Charging: {
            // green breathing
            const float scale = STATUS_EFFECT_CHARGING_MIN_SCALE +
                                STATUS_EFFECT_CHARGING_RANGE_SCALE * _breath(elapsed_ms, STATUS_EFFECT_CHARGING_PERIOD_MS);
            _fillAll(_scale8(STATUS_EFFECT_CHARGING[0], scale),
                     _scale8(STATUS_EFFECT_CHARGING[1], scale),
                     _scale8(STATUS_EFFECT_CHARGING[2], scale));
            return;
        }

        case SysStatusEffect::Pairing: {
            // slow blue blink while advertising
            const bool is_lit = _blink(elapsed_ms, STATUS_EFFECT_PAIRING_PERIOD_MS, STATUS_EFFECT_PAIRING_ON_MS);
            _fillAll(is_lit ? STATUS_EFFECT_PAIRING[0] : 0,
                     is_lit ? STATUS_EFFECT_PAIRING[1] : 0,
                     is_lit ? STATUS_EFFECT_PAIRING[2] : 0);
            return;
        }

        case SysStatusEffect::Error: {
            // red fast blink
            const bool is_lit = _blink(elapsed_ms, STATUS_EFFECT_ERROR_PERIOD_MS, STATUS_EFFECT_ERROR_ON_MS);
            _fillAll(is_lit ? STATUS_EFFECT_ERROR[0] : 0,
                     is_lit ? STATUS_EFFECT_ERROR[1] : 0,
                     is_lit ? STATUS_EFFECT_ERROR[2] : 0);
            return;
        }
    }
}

void Led::_renderJoystickEffect(uint32_t t) {
    const Effects &e = _effects;
    const uint8_t *plain_color = e.color_plain;

    float tilt_magnitude = sqrtf(e.tilt_x * e.tilt_x + e.tilt_y * e.tilt_y);
    if (tilt_magnitude > 1.0f) tilt_magnitude = 1.0f;

    switch (e.user_effect.joystick) {
        case UserEffect::Joystick::Default:
            _fillAll(plain_color[0], plain_color[1], plain_color[2]);
            return;

        case UserEffect::Joystick::BreathePlain: {
            const float scale = USER_EFFECT_BREATHE_MIN_SCALE +
                                USER_EFFECT_BREATHE_RANGE_SCALE * _breath(t, USER_EFFECT_BREATHE_PERIOD_MS);
            _fillAll(_scale8(plain_color[0], scale), _scale8(plain_color[1], scale), _scale8(plain_color[2], scale));
            return;
        }

        case UserEffect::Joystick::BreatheWave: {
            // one bright lobe runs around the strip every 2s TODO
            const float rotation_phase = (float)(t % USER_EFFECT_WAVE_PERIOD_MS) / (float)USER_EFFECT_WAVE_PERIOD_MS;
            for (uint16_t i = 0; i < _led_count; i++) {
                const float led_phase = (float)i / (float)_led_count - rotation_phase;
                const float scale = USER_EFFECT_WAVE_MIN_SCALE +
                                    USER_EFFECT_WAVE_RANGE_SCALE * (0.5f + 0.5f * cosf(led_phase * 6.2831853f));
                _fill(i, _scale8(plain_color[0], scale), _scale8(plain_color[1], scale), _scale8(plain_color[2], scale));
            }
            return;
        }

        case UserEffect::Joystick::RainbowPlain: {
            for (uint16_t i = 0; i < _led_count; i++) {
                uint8_t r, g, b;
                _hsvToRgb((uint8_t)((uint32_t)i * 255 / _led_count), 255, USER_EFFECT_RAINBOW_VALUE, r, g, b);
                _fill(i, r, g, b);
            }
            return;
        }

        case UserEffect::Joystick::RainbowSpin: { // TODO
            for (uint16_t i = 0; i < _led_count; i++) {
                uint8_t r, g, b;
                _hsvToRgb((uint8_t)((uint32_t)i * 255 / _led_count + t / USER_EFFECT_RAINBOW_SPIN_MS_PER_STEP),
                          255, USER_EFFECT_RAINBOW_VALUE, r, g, b);
                _fill(i, r, g, b);
            }
            return;
        }

        case UserEffect::Joystick::TiltFollowPlain: {
            // brightness follows how far the stick is pushed
            const float scale = USER_EFFECT_BREATHE_MIN_SCALE +
                                USER_EFFECT_BREATHE_RANGE_SCALE * tilt_magnitude;
            _fillAll(_scale8(plain_color[0], scale), _scale8(plain_color[1], scale), _scale8(plain_color[2], scale));
            return;
        }

        case UserEffect::Joystick::TiltFollowRainbow: {
            // hue follows the direction of the tilt, brightness its length
            const float tilt_angle = atan2f(e.tilt_y, e.tilt_x);            // -pi to pi
            const uint8_t base_hue = (uint8_t)((tilt_angle + 3.1415927f) * USER_EFFECT_TILT_HUE_PER_RADIAN);
            const uint8_t brightness_level = _scale8(USER_EFFECT_RAINBOW_VALUE,
                                                     USER_EFFECT_WAVE_MIN_SCALE +
                                                     USER_EFFECT_WAVE_RANGE_SCALE * tilt_magnitude);
            for (uint16_t i = 0; i < _led_count; i++) {
                uint8_t r, g, b;
                _hsvToRgb((uint8_t)(base_hue + (uint32_t)i * 255 / _led_count), 255, brightness_level, r, g, b);
                _fill(i, r, g, b);
            }
            return;
        }
    }
}

void Led::_renderKeyFlash(uint32_t elapsed) {
    const Effects &e = _effects;
    if (e.key_flash_duration_ms == 0) return;

    // fade out over the reaction time
    const float scale = 1.0f - (float)elapsed / (float)e.key_flash_duration_ms;

    // the ring has 10 leds on a 12 hour dial, 12 and 6 o'clock are empty:
    // index 0..4 sits at 1..5 o'clock (right), index 5..9 at 7..11 (left)
    const bool is_left_key = (e.key_flash_event == KeyEvent::ShortL || e.key_flash_event == KeyEvent::LongL ||
                       e.key_flash_event == KeyEvent::DoubleL);

    const uint16_t half_count = _led_count / 2;
    const uint16_t first_index = is_left_key ? half_count : 0;
    const uint16_t last_index = is_left_key ? _led_count : half_count;

    const uint8_t r = _scale8(e.key_flash_color[0], scale);
    const uint8_t g = _scale8(e.key_flash_color[1], scale);
    const uint8_t b = _scale8(e.key_flash_color[2], scale);

    for (uint16_t i = first_index; i < last_index; i++) _fill(i, r, g, b);
}

/*******************************************************************************/
