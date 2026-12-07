#pragma once

#include <cstdint>
#include "ws2812.h"



class Led {
    public:
        enum class KeyEvent : uint8_t {
            None,
            ShortL, ShortR,
            DoubleL, DoubleR,
            LongL, LongR
        };

        struct Effects {

            // SysEffect priority (lvl 0 highest): 
            // lvl0: error
            // lvl1: low battery
            // lvl2: boot = idle = pairing = calibrating = usreffect, they are exclusive
            // special: when usb plugged, if user is not using the device (joystick idle and key event not active
            // for a while), SysEffect = Charging. otherwise, SysEffect = ReadyUsrEffect.
            enum class SysStatusEffect : uint8_t {
                Off,
                Idle,           // very dim breathing, tells "alive, not connected"
                Pairing,        // advertising, waiting for a host
                ReadyUsrEffect, // connected, using user effect
                Calibrating,    // blue blink
                LowBattery,     // amber pulse
                Charging,       // green breathing
                Error           // red fast blink
            };

            // short event effect (priority above the background)
            enum class SysEventEffect : uint8_t {
                Boot,           // rainbow sweep, once
                PairDone,       // a host just connected
                PairFail        // pairing attempt ended without a host
            };

            struct UserEffect {
                enum class Joystick : uint8_t {
                    Default,            // Default effect (single color always on)
                    BreathePlain,       // Single color breathing
                    BreatheWave,        // Single color breathing but two brightness center spins around the strip
                    RainbowPlain,       // Static rainbow
                    RainbowSpin,        // Spining rainbow
                    TiltFollowPlain,    // Single color, brightness follows tilt
                    TiltFollowRainbow   // Rainbow color, brightness follows tilt

                    // ... and more (TODO
                } joystick = Joystick::Default;
            };

            SysStatusEffect status_effect = SysStatusEffect::Off;
            // a status change fades the old effect out, then the new one in
            SysStatusEffect pending_status = SysStatusEffect::Off;
            uint32_t        status_transition_started_ms = 0;
            bool            status_transition_active = false;
            UserEffect user_effect = UserEffect{};

            uint32_t status_started_ms = 0;
            uint32_t user_started_ms = 0;

            // one flash per key, each keyeffect independently flash
            // [0] is the right key, [1] the left one, length 0 means idle
            struct KeyFlashState {
                uint32_t started_ms;
                uint32_t length_ms;
            } key_flash[2] = { { 0, 0 }, { 0, 0 } };

            // key flash settings, come from user config
            bool      key_flash_enabled  = true;
            uint8_t   key_flash_mask = 3;             // bit0 left, bit1 right
            uint8_t   key_flash_color[3] = { 255, 255, 255 };
            uint16_t  key_flash_configured_ms = 500;

            // one shot system reaction, sits above the background effect
            uint32_t        event_started_ms = 0;
            uint32_t        event_duration_ms = 0;
            SysEventEffect  event_effect = SysEventEffect::PairDone;

            // the event effect buffer that arrived while another one was playing
            SysEventEffect event_next = SysEventEffect::Boot; // unused until set pending
            uint32_t       event_next_duration_ms = 0;
            bool           event_next_pending = false;

            // caculated and scaled from joystick rx and ry
            float tilt_x = 0.0f;
            float tilt_y = 0.0f;

            uint8_t color_plain[3] = { 0, 224, 189 }; // single color R,G,B, from user config
        };

        // short names
        using SysStatusEffect = Effects::SysStatusEffect;
        using SysEventEffect  = Effects::SysEventEffect;
        using UserEffect      = Effects::UserEffect;

        bool begin(uint8_t pin, uint16_t led_cnt);
        bool isReady() { return _strip != nullptr; }

        void setBasicBrightness(uint8_t percent);
        void setGamma(float gamma);
        // the single 0603 on the board, driven by config and device state
        void setBuiltinLed(bool is_lit);
        void setWhiteBalance(uint8_t r, uint8_t g, uint8_t b);
        void setStatusEffect(SysStatusEffect effect);
        void setUserEffect(const UserEffect &user_effect);
        // color_plain color used by the single color effects, comes from user config
        void setPlainColor(uint8_t r, uint8_t g, uint8_t b);

        const UserEffect& getUserEffect() const { return _effects.user_effect; }
        SysStatusEffect getStatusEffect() { return _effects.status_effect; }
        
        // tilt x,y are [-1.0, 1.0]
        void reactTilt(float x, float y);
        // key reactions, only shown while ReadyUsrEffect owns the strip
        void reactKey(KeyEvent event);
        // which keys flash, in which colour, for how long
        void setKeyFlash(bool enabled, uint8_t key_mask, uint32_t color_rgb, uint16_t duration_ms);
        // one shot system reaction
        // a length of 0 uses the default of that effect
        void reactEvent(SysEventEffect effect, uint32_t duration_ms = 0);

        // drives all animation, call at a steady 20 to 30 ms
        void update();

        // TODO: These two getters can be used when PC reads config.
        // Now is not used
        // SysEffect getSys() const { return _effects.status_effect; }
        // const UserEffect& getUsr() const { return _effects.user_effect; }

    private:
        void _fill(uint8_t index, uint8_t r, uint8_t g, uint8_t b);
        void _fillAll(uint8_t r, uint8_t g, uint8_t b);
        void _setBuiltinLed(bool is_lit); // extra single led on board
        bool _builtin_lit = false;

        // tool to convert hsv to rgb
        void _hsvToRgb(uint8_t h, uint8_t s, uint8_t v, uint8_t &r, uint8_t &g, uint8_t &b);

        // a breathing effect swings between the two bounds once per period
        struct BreathEffectSpec {
            float    min_brightness;
            float    max_brightness;
            uint32_t period_ms;
        };

        // a square wave, lit for the first lit_duration_ms of every period
        struct BlinkEffectSpec {
            uint32_t lit_duration_ms;
            uint32_t period_ms;
        };

        // a list of lit effect intervals, add or remove entries to change event blinks
        // used by pairing effect (event) now
        struct BlinkInterval {
            uint16_t start_ms; // lit start
            uint16_t end_ms;   // lit end
        };
        // helpers used by every effect
        static inline float _breathLevel(const BreathEffectSpec &spec, uint32_t elapsed_ms);
        static inline bool  _blinkLit(const BlinkEffectSpec &spec, uint32_t elapsed_ms);
        static inline bool  _blinkIntervals(const BlinkInterval *intervals, size_t count, uint32_t elapsed_ms);
        static inline uint8_t _scale8(uint8_t original, float multiplier);

        // f(x) = 3x^2 - 2x^3 smoothstep
        static inline float _smoothStep(float low, float high, float value);

        void _startEvent(SysEventEffect effect, uint32_t duration_ms, uint32_t now_ms);
        void _startNextQueuedEvent(uint32_t now_ms);
        void _applyPendingStatus(uint32_t now_ms);
        void _renderStatusEffect(uint32_t elapsed_ms);
        void _renderEventEffect(SysEventEffect effect, uint32_t elapsed_ms);
        void _renderJoystickEffect(uint32_t elapsed_ms);
        void _overlayKeyFlash(uint32_t now_ms);

        // NOTE: an RGB led PWM = basic brightness * _lut[effect brightness * effect color] * white balance
        // which _lut is a sRGB to linear val converter, 
        // and effect brightness = minimum + range * curve
        // the curve is a sine or a square wave, effect brightness and curve are both 0 to 1

        // effect colors of the system effects
        static constexpr uint8_t STATUS_EFFECT_CALIBRATING[3] = {   0, 200, 200 };
        static constexpr uint8_t STATUS_EFFECT_PAIRING[3]     = {   0,  60, 220 };
        static constexpr uint8_t STATUS_EFFECT_LOWBATTERY[3]  = { 255, 140,   0 };
        static constexpr uint8_t STATUS_EFFECT_CHARGING[3]    = {   0, 200,  60 };
        static constexpr uint8_t STATUS_EFFECT_ERROR[3]       = { 220,   0,   0 };

        static constexpr uint8_t EVENT_EFFECT_PAIRDONE[3]     = {   0, 180,  40 };
        static constexpr uint8_t EVENT_EFFECT_PAIRFAIL[3]     = { 220,   0,   0 };

        // key flash strength on the led under the key, then one and two steps away from it
        static constexpr float   KEY_FLASH_STRENGTH[]         = { 1.00f, 0.70f, 0.50f };

        // system effect brightness control

        // boot animation
        // fade the old status effect out, then the new one in (like a breath)
        static constexpr uint32_t STATUS_EFFECT_TRANSITION_MS        = 300;

        static constexpr uint32_t STATUS_EFFECT_BOOT_ANIMATION_MS    = 4000;
        static constexpr float    STATUS_EFFECT_BOOT_TURNS           = 2.5f;
        static constexpr float    STATUS_EFFECT_BOOT_ACCENT_SPAN_DEG = 140.0f;
        static constexpr float    STATUS_EFFECT_BOOT_EDGE_SOFT_DEG   = 75.0f; // gradient bandwidth
        static constexpr float    STATUS_EFFECT_BOOT_RISE_END_RATIO   = 0.45f;
        static constexpr float    STATUS_EFFECT_BOOT_FALL_START_RATIO = 0.80f;
        static constexpr uint8_t  STATUS_EFFECT_BOOT_BASE_COLOR[3]   = {  26, 185, 171 };
        static constexpr uint8_t  STATUS_EFFECT_BOOT_ACCENT_COLOR[3] = { 195, 181, 255 };

        static constexpr BreathEffectSpec STATUS_EFFECT_IDLE_BREATH = { 0.05f, 0.17f, 3200 };
        static constexpr BlinkEffectSpec  STATUS_EFFECT_CALIBRATING_BLINK = { 300, 600 };
        static constexpr BreathEffectSpec STATUS_EFFECT_LOWBATTERY_BREATH = { 0.15f, 1.00f, 1200 };
        static constexpr BreathEffectSpec STATUS_EFFECT_CHARGING_BREATH = { 0.10f, 0.70f, 2500 };
        static constexpr BlinkEffectSpec  STATUS_EFFECT_PAIRING_BLINK = { 400, 800 };
        static constexpr BlinkEffectSpec  STATUS_EFFECT_ERROR_BLINK = { 80, 160 };

        // blink intervals for the pairing effects
        static constexpr BlinkInterval EVENT_EFFECT_PAIRDONE_INTERVALS[] = {
            {   0, 220 },
            { 440, 660 },
            { 880, 1100 }
        };
        static constexpr BlinkInterval EVENT_EFFECT_PAIRFAIL_INTERVALS[] = {
            {   0, 130 },
            { 260, 390 },
            { 520, 650 },
            { 780, 910 },
            { 1040, 1170 }
        };

        // user effect brightness control
        static constexpr BreathEffectSpec USER_EFFECT_BREATHE = { 0.10f, 1.00f, 3000 };
        static constexpr BreathEffectSpec USER_EFFECT_WAVE = { 0.15f, 1.00f, 2000 };
        static constexpr BreathEffectSpec USER_EFFECT_TILT = { 0.10f, 1.00f, 0 };
 
        static constexpr uint8_t  USER_EFFECT_RAINBOW_VALUE            = 180;
        static constexpr uint32_t USER_EFFECT_RAINBOW_SPIN_MS_PER_STEP = 8;  // one hue step per this many ms

        static constexpr float    USER_EFFECT_TILT_HUE_PER_RADIAN     = 40.6f; // 255 / (2 * pi)

        // multiplies every pixel, used by the status transition
        float _frame_scale = 1.0f;

        WS2812      *_strip = nullptr;
        uint16_t    _led_count = 0;

        Effects     _effects;
        uint8_t     _brightness = 30; // base brightness, different from effect brightness
};
