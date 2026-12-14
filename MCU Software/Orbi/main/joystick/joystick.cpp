#include "config.h"
#include "joystick.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if ORBI_DEBUGGING
static const char *TAG = "joy";

#define JOY_I(fmt, ...) ESP_LOGI(TAG, fmt, ##__VA_ARGS__)
#define JOY_W(fmt, ...) ESP_LOGW(TAG, fmt, ##__VA_ARGS__)
#define JOY_E(fmt, ...) ESP_LOGE(TAG, fmt, ##__VA_ARGS__)
#define JOY_V(fmt, ...) ESP_LOGV(TAG, fmt, ##__VA_ARGS__)
#else
#define JOY_I(fmt, ...) do {} while (0)
#define JOY_W(fmt, ...) do {} while (0)
#define JOY_E(fmt, ...) do {} while (0)
#define JOY_V(fmt, ...) do {} while (0)
#endif

// #include "esp_log.h"

bool Joystick::begin() {
    const bool ok1 = _s1.begin();
    const bool ok2 = _s2.begin();
    const bool ok3 = _s3.begin();

    if (!(ok1 && ok2 && ok3)) return false;
    return true;
}

bool Joystick::sensorsOk() const {
    return _s1.isReady() && _s2.isReady() && _s3.isReady();
}

bool Joystick::_sample(float out[9]) {
    TMAG3001 *s[3] = { &_s1, &_s2, &_s3 };

    for (uint8_t i = 0; i < 3; i++) {
        if (!s[i]->read()) return false;

        const TMAG3001::Sample m = s[i]->getMt();
        out[i * 3 + 0] = m.x_mT;
        out[i * 3 + 1] = m.y_mT;
        out[i * 3 + 2] = m.z_mT;
    }
    return true;
}

bool Joystick::calibrate() {
    float avg[9] = {};

    // only a quiet window is trustworthy, a moving stick would bake its
    // position into the bias and make the whole device read off-centre
    bool quiet = false;
    for (uint8_t attempt = 0; (attempt < CALIB_TRIES && !quiet); attempt++) {
        float sum[9] = {};
        float low[9], high[9];

        for (uint16_t n = 0; n < CALIB_SAMPLES; n++) {
            float sample[9];
            if (!_sample(sample)) return false;

            for (int i = 0; i < 9; i++) {
                sum[i] += sample[i];
                if (n == 0 || sample[i] < low[i]) low[i] = sample[i];
                if (n == 0 || sample[i] > high[i]) high[i] = sample[i];
            }

            vTaskDelay(pdMS_TO_TICKS(CALIB_SAMPLE_GAP_MS));
        }

        float peak_peak_val = 0.0f;
        for (int i = 0; i < 9; i++) {
            const float channel_spread = high[i] - low[i];
            if (channel_spread > peak_peak_val) peak_peak_val = channel_spread;
        }

        JOY_I("calib attempt %u: peak_peak_val %.4f mT (limit %.4f)",
                 (unsigned)attempt, (double)peak_peak_val, (double)CALIB_MAX_PP_MT);

        if (peak_peak_val <= CALIB_MAX_PP_MT) {
            for (int i = 0; i < 9; i++) avg[i] = sum[i] / (float)CALIB_SAMPLES;
            quiet = true;
        }
    }

    if (!quiet) {
        JOY_E("calib failed, joystick not stable");
        return false;
    }

    for (int i = 0; i < 9; i++) _b[i] = avg[i];

    // Br, bias and the resting pose are all from this sample frame
    _motion.calibrate(avg, (uint32_t)(esp_timer_get_time() / 1000));

    while (_motion.getZeroRecordStatus() == Motion::ZeroRecordStatus::Pending) {
        vTaskDelay(pdMS_TO_TICKS(CALIB_ZERO_POLL_MS));
        if (!_sample(_b)) return false;

        _motion.update(_b, (uint32_t)(esp_timer_get_time() / 1000));
    }

    if (_motion.getZeroRecordStatus() != Motion::ZeroRecordStatus::Done) {
        // the stick never steady, the bias is still valid but the zero not changed
        JOY_E("calib: zero not captured, stick not steady");
    }

    _pose = _motion.getPose();
    _calibrated = true;

    // ESP_LOGI("joystick", "calibrated: rest u1 %.3f/%.3f/%.3f mT",
    //          avg[0], avg[1], avg[2]);
    return true;
}

bool Joystick::update() {
    if (!_sample(_b)) return false;

    _motion.update(_b, (uint32_t)(esp_timer_get_time() / 1000));
    _pose = _motion.getPose();
    return true;
}
