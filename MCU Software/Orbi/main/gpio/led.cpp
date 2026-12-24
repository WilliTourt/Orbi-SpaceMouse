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
    _strip->setBasicBrightness(_brightness);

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

void Led::setBasicBrightness(uint8_t percent) {
    _brightness = percent > 100 ? 100 : percent;
    if (_strip) _strip->setBasicBrightness(_brightness);
}

void Led::setBuiltinLed(bool is_lit) {
    if (is_lit == _builtin_lit) return;

    _builtin_lit = is_lit;
    _setBuiltinLed(is_lit);
}

void Led::setGamma(float gamma) {
    if (_strip) _strip->setGamma(gamma);
}

void Led::setWhiteBalance(uint8_t r, uint8_t g, uint8_t b) {
    if (_strip) _strip->setWhiteBalance(r, g, b);
}

void Led::setStatusEffect(SysStatusEffect effect) {
    Effects &e = _effects;

    // nothing to do, or the same change is already on its way
    if (e.pending_status == effect) return;

    LED_LOG("status: %s -> %s", status_name(e.pending_status), status_name(effect));
    e.pending_status = effect;
    e.status_transition_started_ms = nowMs();
    e.status_transition_active = true;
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
    if (duration_ms == 0) {
        switch (effect) {
            case SysEventEffect::Boot: duration_ms = STATUS_EFFECT_BOOT_ANIMATION_MS; break;
            case SysEventEffect::PairDone:
            case SysEventEffect::PairFail: duration_ms = 600; break;
        }
    }

    Effects &e = _effects;

    // nothing playing, start right away
    if (e.event_duration_ms == 0) {
        _startEvent(effect, duration_ms, nowMs());
        return;
    }

    // something is playing, hold it back so the running animation is not cut.
    // a second request replaces the held one, older feedback is stale anyway
    LED_LOG("event %s queued, %s still playing",
            event_name(effect), event_name(e.event_effect));

    e.event_next              = effect;
    e.event_next_duration_ms  = duration_ms;
    e.event_next_pending      = true;
}

void Led::_startEvent(SysEventEffect effect, uint32_t duration_ms, uint32_t now_ms) {
    LED_LOG("event: %s for %lums", event_name(effect), (unsigned long)duration_ms);

    _effects.event_effect      = effect;
    _effects.event_started_ms  = now_ms;
    _effects.event_duration_ms = duration_ms;
}

void Led::_startNextQueuedEvent(uint32_t now_ms) {
    Effects &e = _effects;
    if (!e.event_next_pending) return;

    e.event_next_pending = false;
    _startEvent(e.event_next, e.event_next_duration_ms, now_ms);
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

    // side 0 is the right key, side 1 the left one
    uint8_t side = 0;
    switch (event) {
        case KeyEvent::ShortR:
        case KeyEvent::DoubleR:
        case KeyEvent::LongR:
            side = 0;
            break;
        case KeyEvent::ShortL:
        case KeyEvent::DoubleL:
        case KeyEvent::LongL:
            side = 1;
            break;
        default: return;
    }

    // the mask decides which keys are allowed to flash, bit0 left, bit1 right
    if (!(e.key_flash_mask & (side == 0 ? 0x02 : 0x01))) return;

    LED_LOG("key reaction: %s for %lums", key_name(event), (unsigned long)e.key_flash_configured_ms);

    // only this side restarts, the other one keeps its own progress
    e.key_flash[side].started_ms = nowMs();
    e.key_flash[side].length_ms  = e.key_flash_configured_ms;
}

void Led::forceStatusEffect(SysStatusEffect effect) {
    Effects &e = _effects;

    LED_LOG("forced to change led status: %s", status_name(effect));
    e.pending_status = effect;
    e.status_transition_active = false;
    e.event_duration_ms = 0;
    _applyPendingStatus(nowMs());
}

void Led::update() {
    if (!_strip) return;

    Effects &e = _effects;
    const uint32_t now = nowMs();

    // status change fades the old effect, then brightens the new one
    _frame_scale = 1.0f;
    if (e.status_transition_active) {
        const uint32_t half_ms = STATUS_EFFECT_TRANSITION_MS / 2;
        const uint32_t elapsed = now - e.status_transition_started_ms;

        if (elapsed < half_ms) {
            _frame_scale = 1.0f - (float)elapsed / (float)half_ms;
        } else if (elapsed < STATUS_EFFECT_TRANSITION_MS) {
            _applyPendingStatus(now);
            _frame_scale = (float)(elapsed - half_ms) / (float)half_ms;
        } else {
            _applyPendingStatus(now);
            e.status_transition_active = false;
        }
    }

    if (e.event_duration_ms != 0 && (now - e.event_started_ms) >= e.event_duration_ms) {
        e.event_duration_ms = 0;
        _startNextQueuedEvent(now);
    }

    if (e.event_duration_ms != 0) {
        _frame_scale = 1.0f;
        _renderEventEffect(e.event_effect, now - e.event_started_ms);
    } else if (e.status_effect != SysStatusEffect::ReadyUsrEffect) {
        _renderStatusEffect(now - e.status_started_ms);
    } else {
        // the joystick effect is the background, the key flashes on the top of it
        _renderJoystickEffect(now - e.user_started_ms);
        _overlayKeyFlash(now);
    }
    _strip->refresh();
}

void Led::_applyPendingStatus(uint32_t now_ms) {
    Effects &e = _effects;
    if (e.status_effect == e.pending_status) return;

    e.status_effect = e.pending_status;
    e.status_started_ms = now_ms;

    if (e.status_effect == SysStatusEffect::ReadyUsrEffect) {
        e.user_started_ms = now_ms;                // the animation starts at its first frame
        e.key_flash[0].length_ms = 0;
        e.key_flash[1].length_ms = 0;
    }
}

void Led::_fill(uint8_t index, uint8_t r, uint8_t g, uint8_t b) {
    if (index >= _led_count) return;

    if (_frame_scale >= 1.0f) {
        _strip->setColor(index, r, g, b);
    } else {
        _strip->setColor(index, _scale8(r, _frame_scale), _scale8(g, _frame_scale), _scale8(b, _frame_scale));
    }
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

inline float Led::_smoothStep(float low, float high, float value) {
    if (high <= low) return value >= high ? 1.0f : 0.0f;

    float normalized = (value - low) / (high - low);
    if (normalized < 0.0f) normalized = 0.0f;
    if (normalized > 1.0f) normalized = 1.0f;
    return normalized * normalized * (3.0f - 2.0f * normalized);
}

inline float Led::_breathLevel(const BreathEffectSpec &spec, uint32_t elapsed_ms) {
    const float effect_progress = (float)(elapsed_ms % spec.period_ms) / (float)spec.period_ms;
    const float curve = 0.5f - 0.5f * cosf(effect_progress * 2 * M_PI);  // 0 ... 1 ... 0
    return spec.min_brightness +
           (spec.max_brightness - spec.min_brightness) * curve;
}

inline bool Led::_blinkIntervals(const BlinkInterval *intervals, size_t count, uint32_t elapsed_ms) {
    for (size_t index = 0; index < count; index++) {
        if (elapsed_ms >= intervals[index].start_ms && elapsed_ms < intervals[index].end_ms) return true;
    }
    return false;
}

inline bool Led::_blinkLit(const BlinkEffectSpec &spec, uint32_t elapsed_ms) {
    return (elapsed_ms % spec.period_ms) < spec.lit_duration_ms;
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
        case SysEventEffect::Boot: {
            // a two-color ring spins, and brightness goes 0 - 100 - 0 smoothly
            // colors: base and accent, accent is a segment of the ring, the rest is base

            const uint32_t duration_ms = _effects.event_duration_ms;
            if (elapsed_ms >= duration_ms) { _fillAll(0, 0, 0); return; }

            const float anim_progress = (float)elapsed_ms / (float)duration_ms;

            // slow rise from "0 at anim_progress 0.0" to RISE_END_RATIO, 
            // then a "brightness 1 plateau" from RISE_END_RATIO to FALL_START_RATIO,
            // then a slow fall from "FALL_START_RATIO at 1" to "0 at anim_progress 1.0"
            const float brightness =
                _smoothStep(0.0f, STATUS_EFFECT_BOOT_RISE_END_RATIO, anim_progress) *
                (1.0f - _smoothStep(STATUS_EFFECT_BOOT_FALL_START_RATIO, 1.0f, anim_progress));

            const float rotation = anim_progress * STATUS_EFFECT_BOOT_TURNS * 360.0f; // linear rot
            const float half_span = STATUS_EFFECT_BOOT_ACCENT_SPAN_DEG * 0.5f;

            for (uint16_t index = 0; index < _led_count; index++) {
                // calc each led's color and brightness based on

                const float led_angle = 360.0f * (float)index / (float)_led_count;

                float delta = fmodf(led_angle - rotation, 360.0f);
                if (delta > 180.0f) delta -= 360.0f;
                if (delta < -180.0f) delta += 360.0f;

                const float accent_blend = _smoothStep(0.0f, 1.0f,
                    (half_span + STATUS_EFFECT_BOOT_EDGE_SOFT_DEG * 0.5f - fabsf(delta)) /
                    STATUS_EFFECT_BOOT_EDGE_SOFT_DEG); // accent color percentage with smoothy transition

                const float red   = STATUS_EFFECT_BOOT_BASE_COLOR[0] +
                                    (STATUS_EFFECT_BOOT_ACCENT_COLOR[0] - STATUS_EFFECT_BOOT_BASE_COLOR[0]) * accent_blend;
                const float green = STATUS_EFFECT_BOOT_BASE_COLOR[1] +
                                    (STATUS_EFFECT_BOOT_ACCENT_COLOR[1] - STATUS_EFFECT_BOOT_BASE_COLOR[1]) * accent_blend;
                const float blue  = STATUS_EFFECT_BOOT_BASE_COLOR[2] +
                                    (STATUS_EFFECT_BOOT_ACCENT_COLOR[2] - STATUS_EFFECT_BOOT_BASE_COLOR[2]) * accent_blend;

                _fill(index,
                      _scale8((uint8_t)(red + 0.5f), brightness),
                      _scale8((uint8_t)(green + 0.5f), brightness),
                      _scale8((uint8_t)(blue + 0.5f), brightness));
            }
            return;
        }

        case SysEventEffect::PairDone: {
            const bool is_lit = _blinkIntervals(EVENT_EFFECT_PAIRDONE_INTERVALS,
                    sizeof(EVENT_EFFECT_PAIRDONE_INTERVALS) / sizeof(EVENT_EFFECT_PAIRDONE_INTERVALS[0]),
                    elapsed_ms);
            _fillAll(is_lit ? EVENT_EFFECT_PAIRDONE[0] : 0,
                     is_lit ? EVENT_EFFECT_PAIRDONE[1] : 0,
                     is_lit ? EVENT_EFFECT_PAIRDONE[2] : 0);
            return;
        }

        case SysEventEffect::PairFail: {
            const bool is_lit = _blinkIntervals(EVENT_EFFECT_PAIRFAIL_INTERVALS,
                    sizeof(EVENT_EFFECT_PAIRFAIL_INTERVALS) / sizeof(EVENT_EFFECT_PAIRFAIL_INTERVALS[0]),
                    elapsed_ms);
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
            const float brightness = _breathLevel(STATUS_EFFECT_IDLE_BREATH, elapsed_ms);
            const uint8_t *plain_color = e.color_plain;
            _fillAll(_scale8(plain_color[0], brightness), _scale8(plain_color[1], brightness), _scale8(plain_color[2], brightness));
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
            const bool is_lit = _blinkLit(STATUS_EFFECT_CALIBRATING_BLINK, elapsed_ms);
            _fillAll(is_lit ? STATUS_EFFECT_CALIBRATING[0] : 0,
                     is_lit ? STATUS_EFFECT_CALIBRATING[1] : 0,
                     is_lit ? STATUS_EFFECT_CALIBRATING[2] : 0);
            return;
        }

        case SysStatusEffect::LowBattery: {
            // amber pulse
            const float brightness = _breathLevel(STATUS_EFFECT_LOWBATTERY_BREATH, elapsed_ms);
            _fillAll(_scale8(STATUS_EFFECT_LOWBATTERY[0], brightness),
                     _scale8(STATUS_EFFECT_LOWBATTERY[1], brightness),
                     _scale8(STATUS_EFFECT_LOWBATTERY[2], brightness));
            return;
        }

        case SysStatusEffect::Charging: {
            // green breathing
            const float brightness = _breathLevel(STATUS_EFFECT_CHARGING_BREATH, elapsed_ms);
            _fillAll(_scale8(STATUS_EFFECT_CHARGING[0], brightness),
                     _scale8(STATUS_EFFECT_CHARGING[1], brightness),
                     _scale8(STATUS_EFFECT_CHARGING[2], brightness));
            return;
        }

        case SysStatusEffect::Pairing: {
            // slow blue blink while advertising
            const bool is_lit = _blinkLit(STATUS_EFFECT_PAIRING_BLINK, elapsed_ms);
            _fillAll(is_lit ? STATUS_EFFECT_PAIRING[0] : 0,
                     is_lit ? STATUS_EFFECT_PAIRING[1] : 0,
                     is_lit ? STATUS_EFFECT_PAIRING[2] : 0);
            return;
        }

        case SysStatusEffect::UsbDownload: { 
            setBasicBrightness(85);

            _fillAll(0, 0, 0);
            _fill(0, 255, 233, 0);
            _fill(2, 255, 233, 0);
            _fill(4, 255, 233, 0);
            _fill(5, 255, 233, 0);
            _fill(7, 255, 233, 0);
            _fill(9, 255, 233, 0);
            return;
        }

        case SysStatusEffect::Error: {
            // red fast blink
            const bool is_lit = _blinkLit(STATUS_EFFECT_ERROR_BLINK, elapsed_ms);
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
            const float brightness = _breathLevel(USER_EFFECT_BREATHE, t);
            _fillAll(_scale8(plain_color[0], brightness), _scale8(plain_color[1], brightness), _scale8(plain_color[2], brightness));
            return;
        }

        case UserEffect::Joystick::BreatheWave: {
            // one bright lobe runs around the strip every 2s TODO
            const float rotation_phase = (float)(t % USER_EFFECT_WAVE.period_ms) / (float)USER_EFFECT_WAVE.period_ms;
            for (uint16_t i = 0; i < _led_count; i++) {
                const float led_phase = (float)i / (float)_led_count - rotation_phase;
                const float curve = 0.5f + 0.5f * cosf(led_phase * 6.2831853f);
                const float brightness = USER_EFFECT_WAVE.min_brightness +
                    (USER_EFFECT_WAVE.max_brightness - USER_EFFECT_WAVE.min_brightness) * curve;
                _fill(i, _scale8(plain_color[0], brightness), _scale8(plain_color[1], brightness), _scale8(plain_color[2], brightness));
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
            const float brightness = USER_EFFECT_TILT.min_brightness +
                (USER_EFFECT_TILT.max_brightness - USER_EFFECT_TILT.min_brightness) * tilt_magnitude;
            _fillAll(_scale8(plain_color[0], brightness), _scale8(plain_color[1], brightness), _scale8(plain_color[2], brightness));
            return;
        }

        case UserEffect::Joystick::TiltFollowRainbow: {
            // hue follows the direction of the tilt, brightness its length
            const float tilt_angle = atan2f(e.tilt_y, e.tilt_x);            // -pi to pi
            const uint8_t base_hue = (uint8_t)((tilt_angle + 3.1415927f) * USER_EFFECT_TILT_HUE_PER_RADIAN);
            const uint8_t brightness_level = _scale8(USER_EFFECT_RAINBOW_VALUE,
                                                     USER_EFFECT_TILT.min_brightness +
                                                     (USER_EFFECT_TILT.max_brightness -
                                                      USER_EFFECT_TILT.min_brightness) * tilt_magnitude);
            for (uint16_t i = 0; i < _led_count; i++) {
                uint8_t r, g, b;
                _hsvToRgb((uint8_t)(base_hue + (uint32_t)i * 255 / _led_count), 255, brightness_level, r, g, b);
                _fill(i, r, g, b);
            }
            return;
        }
    }
}

void Led::_overlayKeyFlash(uint32_t now_ms) {
    Effects &e = _effects;

    // led index 0 to 4 for right, 5 to 9 for left
    const uint16_t half_count = _led_count / 2;

    for (uint8_t side = 0; side < 2; side++) {
        Effects::KeyFlashState &flash = e.key_flash[side];
        if (flash.length_ms == 0) continue;

        const uint32_t elapsed = now_ms - flash.started_ms;
        if (elapsed >= flash.length_ms) { flash.length_ms = 0; continue; }

        // 1 at the moment of the press, 0 when it ends
        const float fade = 1.0f - (float)elapsed / (float)flash.length_ms;

        // blend the flash color over the background
        // side 0 is the right half, side 1 the left
        const uint8_t first_index = (side == 0) ? 0 : half_count;

        // the led right under the key sits in the middle of its half
        const uint8_t key_index = first_index + 2;
        for (uint8_t index = first_index; index < first_index + 5; index++) {
            const uint8_t dist = (index > key_index) ? (index - key_index) : (key_index - index);
            if (dist > 2) continue;

            const float strength = KEY_FLASH_STRENGTH[dist] * fade;

            uint8_t r = 0, g = 0, b = 0;
            if (!_strip->getColor(index, r, g, b)) continue;

            _fill(index,
                  (uint8_t)(r + (e.key_flash_color[0] - r) * strength),
                  (uint8_t)(g + (e.key_flash_color[1] - g) * strength),
                  (uint8_t)(b + (e.key_flash_color[2] - b) * strength));
        }
    }
}

/*******************************************************************************/
