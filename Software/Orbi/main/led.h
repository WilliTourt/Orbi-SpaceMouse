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

            struct UsrEffect {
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

                struct Key { // note: these effects should trigger when key is pressed DOWN
                    enum class ShortPress : uint8_t {
                        None,
                        ShortPressL,
                        ShortPressR,
                        ShortPressBoth
                    };
                    // no double effects, will be two short effects? TODO

                    enum class LongPress : uint8_t {
                        None,
                        LongPressL,
                        LongPressR,
                        LongPressBoth
                    };
                };
     
                Key::ShortPress short_press = Key::ShortPress::None;
                Key::LongPress  long_press  = Key::LongPress::None;
            };

            SysStatusEffect sys = SysStatusEffect::Off;
            UsrEffect usr = UsrEffect{};

            uint32_t sys_started = 0;
            uint32_t usr_started = 0;

            // key reaction in progress, key_len_ms == 0 means there is none
            uint32_t key_started_ms = 0;
            uint32_t key_len_ms = 0;
            KeyEvent key_event = KeyEvent::None;

            // key flash settings, come from user config
            uint8_t   key_mask = 3;             // bit0 left, bit1 right
            uint8_t   color_key[3] = { 255, 255, 255 };
            uint16_t  key_flash_ms = 120;

            // one shot system reaction, sits above the background effect
            uint32_t        event_started_ms = 0;
            uint32_t        event_len_ms = 0;
            SysEventEffect  event = SysEventEffect::PairDone;

            // caculated and scaled from joystick rx and ry
            float tilt_x = 0.0f;
            float tilt_y = 0.0f;

            uint8_t color_plain[3] = { 0, 224, 189 }; // single color R,G,B, from user config
        };

        // short names
        using SysStatusEffect = Effects::SysStatusEffect;
        using SysEventEffect  = Effects::SysEventEffect;
        using UsrEffect       = Effects::UsrEffect;

        bool begin(uint8_t pin, uint16_t count);
        bool isReady() { return _strip != nullptr; }

        void setBrightness(uint8_t percent);
        void setSysEffects(SysStatusEffect effect);
        void setUsrEffects(const UsrEffect &usr);
        // color_plain color used by the single color effects, comes from user config
        void setPlainColor(uint8_t r, uint8_t g, uint8_t b);

        const UsrEffect& getUsrEffects() const { return _effects.usr; }
        SysStatusEffect getSysEffects() { return _effects.sys; }
        
        // tilt x,y are [-1.0, 1.0]
        void reactTilt(float x, float y);
        // key reactions, only shown while ReadyUsrEffect owns the strip
        void reactKey(KeyEvent event);
        // which keys flash, in which colour, for how long
        void setKeyEffect(uint8_t mask, uint32_t rgb, uint16_t flash_ms);
        // one shot system reaction
        void reactEvent(SysEventEffect effect, uint32_t len_ms);

        // call at a steady 20..30 ms; drives all animation
        void update();

        // TODO: These two getters can be used when PC reads config.
        // Now is not used
        // SysEffect getSys() const { return _effects.sys; }
        // const UsrEffect& getUsr() const { return _effects.usr; }

    private:
        void _fill(uint8_t index, uint8_t r, uint8_t g, uint8_t b);
        void _fillAll(uint8_t r, uint8_t g, uint8_t b);
        void _setStatusLed(bool on); // extra single led on board

        // tool to convert hsv to rgb
        void _hsv(uint8_t h, uint8_t s, uint8_t v, uint8_t &r, uint8_t &g, uint8_t &b);
        // helpers used by every effect
        static inline float _breath(uint32_t now_sub_start_t_ms, uint32_t period_ms);
        static inline bool _blink(uint32_t now_sub_start_t_ms, uint32_t period_ms, uint32_t on_ms);
        static inline uint8_t _scale8(uint8_t original, float multiplier);
        
        void _applySysEffect(uint32_t now_sub_start_ms);
        void _applySysEvent(SysEventEffect effect, uint32_t now_sub_start_ms);
        void _applyJoystick(uint32_t now_sub_start_ms);
        void _applyKey(uint32_t now_sub_start_ms);

        // how long a key reaction sits over the joystick animation
        static constexpr uint32_t KEY_SHORT_MS = 120;
        static constexpr uint32_t KEY_LONG_MS  = 200;

        // colours of the system effects. boot is a rainbow and idle/ready use
        // the user colour, so those three have no constant here
        static constexpr uint8_t SYS_STATUS_EFF_CALIBRATING[3] = {   0, 200, 200 };
        static constexpr uint8_t SYS_STATUS_EFF_PAIRING[3]     = {   0,  60, 220 };
        static constexpr uint8_t SYS_STATUS_EFF_LOWBATTERY[3]  = { 255, 140,   0 };
        static constexpr uint8_t SYS_STATUS_EFF_CHARGING[3]    = {   0, 200,  60 };
        static constexpr uint8_t SYS_STATUS_EFF_ERROR[3]       = { 220,   0,   0 };

        static constexpr uint8_t SYS_EVENT_EFF_PAIRDONE[3]     = {   0, 180,  40 };
        static constexpr uint8_t SYS_EVENT_EFF_PAIRFAIL[3]     = { 220,   0,   0 };

        // the key reaction is a white flash, only its brightness changes
        static constexpr uint8_t KEY_EVENT_EFF_FLASH[3]        = { 200, 220, 255 };

        WS2812      *_strip = nullptr;
        uint16_t    _led_count = 0;

        Effects     _effects;
        uint8_t     _brightness = 30; // base brightness, different from effect brightness
};
