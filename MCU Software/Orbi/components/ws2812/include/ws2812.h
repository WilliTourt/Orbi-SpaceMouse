#pragma once

#include <cstdint>
#include "led_strip.h"

class WS2812 {
    public:
        WS2812(uint8_t pin, uint16_t num_leds);
        ~WS2812();

        bool begin();
        void setColor(uint16_t index, uint8_t r, uint8_t g, uint8_t b);
        void setColor(uint8_t r, uint8_t g, uint8_t b);
        bool getColor(uint16_t index, uint8_t &r, uint8_t &g, uint8_t &b); // read back can be used for overlay blending
        // void setBrightness(uint16_t index, uint8_t percent);
        void setBasicBrightness(uint8_t percent);

        void setGamma(float gamma);
        float getGamma() const { return _gamma; }

        // per channel gain, compensates the different led effciencies
        void setWhiteBalance(uint8_t r, uint8_t g, uint8_t b);
        const uint8_t *getWhiteBalance() const { return _white_balance; }

        void refresh();
        void reset();

    private:
        uint8_t _mapBrightness(uint8_t color_hex, uint8_t channel); // from sRGB to linear pwm val
        void    _rebuildLut(float gamma); // calc lut after gamma changed

        uint8_t _pin;
        uint16_t _num_leds;

        using RGB = uint8_t[3];
        RGB* _color;
        uint8_t _brightness;
        float   _gamma;
        RGB _white_balance; // ws2812 rgb effciency is different for each channel, wb used for compensation
        uint8_t _lut[256];  // from sRGB to linear with gamma applied

        led_strip_handle_t _strip; // led_strip_t*
};
