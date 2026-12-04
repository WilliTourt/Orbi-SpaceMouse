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
            UserEffect user_effect = UserEffect{};

            uint32_t status_started_ms = 0;
            uint32_t user_started_ms = 0;

            // key reaction in progress, key_flash_duration_ms == 0 means there is none
            uint32_t key_flash_started_ms = 0;
            uint32_t key_flash_duration_ms = 0;
            KeyEvent key_flash_event = KeyEvent::None;

            // key flash settings, come from user config
            bool      key_flash_enabled  = true;
            uint8_t   key_flash_mask = 3;             // bit0 left, bit1 right
            uint8_t   key_flash_color[3] = { 255, 255, 255 };
            uint16_t  key_flash_configured_ms = 500;

            // one shot system reaction, sits above the background effect
            uint32_t        event_started_ms = 0;
            uint32_t        event_duration_ms = 0;
            SysEventEffect  event_effect = SysEventEffect::PairDone;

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

        void setBrightness(uint8_t percent);
        void setGamma(float gamma);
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
        void reactEvent(SysEventEffect effect, uint32_t duration_ms);

        // drives all animation, call at a steady 20 to 30 ms
        void update();

        // TODO: These two getters can be used when PC reads config.
        // Now is not used
        // SysEffect getSys() const { return _effects.status_effect; }
        // const UserEffect& getUsr() const { return _effects.user_effect; }

    private:
        void _fill(uint8_t index, uint8_t r, uint8_t g, uint8_t b);
        void _fillAll(uint8_t r, uint8_t g, uint8_t b);
        void _setBuiltinLed(bool on); // extra single led on board

        // tool to convert hsv to rgb
        void _hsvToRgb(uint8_t h, uint8_t s, uint8_t v, uint8_t &r, uint8_t &g, uint8_t &b);
        // helpers used by every effect
        static inline float _breath(uint32_t elapsed_ms, uint32_t period_ms);
        static inline bool _blink(uint32_t elapsed_ms, uint32_t period_ms, uint32_t on_ms);
        static inline uint8_t _scale8(uint8_t original, float multiplier);
        
        void _renderStatusEffect(uint32_t elapsed_ms);
        void _renderEventEffect(SysEventEffect effect, uint32_t elapsed_ms);
        void _renderJoystickEffect(uint32_t elapsed_ms);
        void _renderKeyFlash(uint32_t elapsed_ms);

        // colors of the system effects
        static constexpr uint8_t STATUS_EFFECT_CALIBRATING[3] = {   0, 200, 200 };
        static constexpr uint8_t STATUS_EFFECT_PAIRING[3]     = {   0,  60, 220 };
        static constexpr uint8_t STATUS_EFFECT_LOWBATTERY[3]  = { 255, 140,   0 };
        static constexpr uint8_t STATUS_EFFECT_CHARGING[3]    = {   0, 200,  60 };
        static constexpr uint8_t STATUS_EFFECT_ERROR[3]       = { 220,   0,   0 };

        static constexpr uint8_t EVENT_EFFECT_PAIRDONE[3]     = {   0, 180,  40 };
        static constexpr uint8_t EVENT_EFFECT_PAIRFAIL[3]     = { 220,   0,   0 };

        // brightness of an effect is "minimum + range * curve", the curve is a
        // breathing sine or a square wave, both 0 .. 1
        static constexpr uint32_t STATUS_EFFECT_BOOT_SWEEP_MS          = 1200;
        static constexpr uint8_t  STATUS_EFFECT_BOOT_SWEEP_VALUE       = 200;
        static constexpr uint32_t STATUS_EFFECT_BOOT_HUE_STEP_MS       = 3;   // one hue step per this many ms

        static constexpr uint32_t STATUS_EFFECT_IDLE_PERIOD_MS         = 3200;
        static constexpr float    STATUS_EFFECT_IDLE_MIN_SCALE         = 0.05f;
        static constexpr float    STATUS_EFFECT_IDLE_RANGE_SCALE       = 0.12f;

        static constexpr uint32_t STATUS_EFFECT_CALIBRATING_PERIOD_MS  = 600;
        static constexpr uint32_t STATUS_EFFECT_CALIBRATING_ON_MS      = 300;

        static constexpr uint32_t STATUS_EFFECT_LOWBATTERY_PERIOD_MS   = 1200;
        static constexpr float    STATUS_EFFECT_LOWBATTERY_MIN_SCALE   = 0.15f;
        static constexpr float    STATUS_EFFECT_LOWBATTERY_RANGE_SCALE = 0.85f;

        static constexpr uint32_t STATUS_EFFECT_CHARGING_PERIOD_MS     = 2500;
        static constexpr float    STATUS_EFFECT_CHARGING_MIN_SCALE     = 0.10f;
        static constexpr float    STATUS_EFFECT_CHARGING_RANGE_SCALE   = 0.60f;

        static constexpr uint32_t STATUS_EFFECT_PAIRING_PERIOD_MS      = 800;
        static constexpr uint32_t STATUS_EFFECT_PAIRING_ON_MS          = 400;

        static constexpr uint32_t STATUS_EFFECT_ERROR_PERIOD_MS        = 160;
        static constexpr uint32_t STATUS_EFFECT_ERROR_ON_MS            = 80;

        static constexpr uint32_t EVENT_EFFECT_PAIRDONE_FIRST_MS       = 120;
        static constexpr uint32_t EVENT_EFFECT_PAIRDONE_SECOND_FROM_MS = 260;
        static constexpr uint32_t EVENT_EFFECT_PAIRDONE_SECOND_TO_MS   = 380;
        static constexpr uint32_t EVENT_EFFECT_PAIRFAIL_PERIOD_MS      = 260;
        static constexpr uint32_t EVENT_EFFECT_PAIRFAIL_ON_MS          = 130;

        static constexpr uint32_t USER_EFFECT_BREATHE_PERIOD_MS        = 3000;
        static constexpr float    USER_EFFECT_BREATHE_MIN_SCALE        = 0.10f;
        static constexpr float    USER_EFFECT_BREATHE_RANGE_SCALE      = 0.90f;
 
        static constexpr uint32_t USER_EFFECT_WAVE_PERIOD_MS           = 2000;
        static constexpr float    USER_EFFECT_WAVE_MIN_SCALE           = 0.15f;
        static constexpr float    USER_EFFECT_WAVE_RANGE_SCALE         = 0.85f;
 
        static constexpr uint8_t  USER_EFFECT_RAINBOW_VALUE            = 180;
        static constexpr uint32_t USER_EFFECT_RAINBOW_SPIN_MS_PER_STEP = 8;  // one hue step per this many ms

        static constexpr float    USER_EFFECT_TILT_HUE_PER_RADIAN     = 40.6f; // 255 / (2 * pi)

        WS2812      *_strip = nullptr;
        uint16_t    _led_count = 0;

        Effects     _effects;
        uint8_t     _brightness = 30; // base brightness, different from effect brightness
};
