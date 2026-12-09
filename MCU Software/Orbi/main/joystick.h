#pragma once

#include "config.h"
#include "motion.h"
#include "tmag3001.h"

class Joystick {
    public:

        bool begin();
        bool calibrate(); // must be called with the stick untouched

        // one sample + one LM step
        // returns false if a sensor read failed
        bool update();

        bool isCalibrated() const { return _calibrated; }

        // calibration results for persistence
        void getCalibration(float br[3], float zero[6]) const { _motion.getCalibration(br, zero); }
        bool sensorsOk() const;

        const Motion::Pose& getPose() const { return _pose; }
        const float* getSample() const { return _b; }

    private:
        // calibration only runs on a steady state: a window of samples
        // has to stay within CALIB_MAX_PP_MT
        static constexpr uint16_t CALIB_SAMPLES     = 500;
        static constexpr uint16_t CALIB_SAMPLE_GAP_MS = 2;  // 500 * 2ms = 1s per window
        static constexpr uint16_t CALIB_ZERO_POLL_MS  = 24; // while waiting for the stick to settle
        // keep waiting while the device is not stable (maybe user just turned on the device and still holding it)
        static constexpr uint8_t  CALIB_TRIES         = 30;
        static constexpr float CALIB_MAX_PP_MT = 0.65f;     // peak to peak over a window

        bool _sample(float out[9]);
        
        TMAG3001 _s1{ CFG_IIC_A_SDA, CFG_IIC_A_SCL, TMAG3001::AddrPin::toGND };
        TMAG3001 _s2{ CFG_IIC_A_SDA, CFG_IIC_A_SCL, TMAG3001::AddrPin::toVCC };
        TMAG3001 _s3{ CFG_IIC_B_SDA, CFG_IIC_B_SCL, TMAG3001::AddrPin::toVCC };

        Motion _motion;

    public:
        float getResidual() const { return _motion.getResidual(); }

    private:
        Motion::Pose _pose{}; // latest pose
        float _b[9] = {}; // latest raw values, 9 floats (u1 xyz, u2 xyz, u3 xyz)

        bool _calibrated = false;
};
