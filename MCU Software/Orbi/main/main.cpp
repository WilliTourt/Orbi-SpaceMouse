#include <cmath>
#include <cstdio>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "config.h"
#include "hid.h"
#include "joystick.h"
#include "key.h"
#include "led.h"
#include "ws2812.h"
#include "pwr.h"
#include "sys.h"
#include "tasks.h"
#include "tmag3001.h"



// TODOs:
// [x] PC Software
// [x] PC software <--> Device protocol
// [x] joystick recalibration -> PC software configure?
// [x] UserConfig _blob.cfg has many things to be writable by PC, and to be attached to who need it
// [ ] Multi host
// [x] HID over USB
// [ ] OTA
// [ ] LP
// [ ] TMAG and AXP INT
// [ ] ...



#if ORBI_DEBUGGING
static const char *TAG = "MAIN";

// one isolated test at a time
// 1 = keys    (Key1 = IO39, Key2 = IO11)
// 2 = leds    (WS2812 x10 on IO45)
// 3 = power   (AXP202 on bus B, read only)
// 4 = gamma   (rgb led strip gamma and wb calib)
// 5 = tmag    (TMAG3001 x3, field in mT and chip temperature)
// 6 = full    (Sys state machine, same as production but keeps the log)
#define ORBI_TEST 5
#endif



static inline uint32_t now_ms() { return (uint32_t)(esp_timer_get_time() / 1000); }

/* ============================ test 1: keys ============================= */

#if ORBI_DEBUGGING && ORBI_TEST == 1

static void test_keys() {
    Key k1((gpio_num_t)CFG_PIN_KEY1);
    Key k2((gpio_num_t)CFG_PIN_KEY2);

    ESP_LOGI(TAG, "key1 io%d begin=%d", CFG_PIN_KEY1, (int)k1.begin());
    ESP_LOGI(TAG, "key2 io%d begin=%d", CFG_PIN_KEY2, (int)k2.begin());
    ESP_LOGI(TAG, "resting levels: key1=%d key2=%d (1 = released, 0 = pressed)",
             gpio_get_level((gpio_num_t)CFG_PIN_KEY1), gpio_get_level((gpio_num_t)CFG_PIN_KEY2));

    uint32_t last_report = now_ms();

    for (;;) {
        k1.update();
        k2.update();

        if (k1.isSingleClicked()) ESP_LOGI(TAG, "KEY1 click");
        if (k1.isDoubleClicked()) ESP_LOGI(TAG, "KEY1 double");
        if (k1.isLongPressed())   ESP_LOGI(TAG, "KEY1 long");

        if (k2.isSingleClicked()) ESP_LOGI(TAG, "KEY2 click");
        if (k2.isDoubleClicked()) ESP_LOGI(TAG, "KEY2 double");
        if (k2.isLongPressed())   ESP_LOGI(TAG, "KEY2 long");

        const uint32_t now = now_ms();
        if (now - last_report >= 2000) {
            last_report = now;
            ESP_LOGI(TAG, "idle, levels key1=%d key2=%d",
                     gpio_get_level((gpio_num_t)CFG_PIN_KEY1),
                     gpio_get_level((gpio_num_t)CFG_PIN_KEY2));
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

#endif

/* ============================ test 2: leds ============================= */

#if ORBI_DEBUGGING && ORBI_TEST == 2

static const char *sys_effect_name(Led::SysEffect e) {
    switch (e) {
        case Led::SysEffect::Off:            return "Off";
        case Led::SysEffect::Boot:           return "Boot";
        case Led::SysEffect::Idle:           return "Idle";
        case Led::SysEffect::ReadyUsrEffect: return "ReadyUsrEffect";
        case Led::SysEffect::Calibrating:    return "Calibrating";
        case Led::SysEffect::LowBattery:     return "LowBattery";
        case Led::SysEffect::Charging:       return "Charging";
        case Led::SysEffect::Error:          return "Error";
    }
    return "?";
}

static void test_leds() {
    Led led;
    ESP_LOGI(TAG, "ws2812 begin=%d", (int)led.begin(CFG_PIN_WS2812, CFG_WS2812_COUNT));
    led.setBrightness(30);
    led.setPlainColor(0, 64, 255);

    Key k1((gpio_num_t)CFG_PIN_KEY1);
    k1.begin();

    const Led::SysEffect order[] = {
        Led::SysEffect::Boot,           Led::SysEffect::Idle,
        Led::SysEffect::ReadyUsrEffect, Led::SysEffect::Calibrating,
        Led::SysEffect::LowBattery,     Led::SysEffect::Charging,
        Led::SysEffect::Error,          Led::SysEffect::Off,
    };
    const uint32_t hold_ms = 3000;
    int idx = 0;

    led.setSysEffects(order[idx]);
    ESP_LOGI(TAG, "effect: %s (hold %lums)", sys_effect_name(order[idx]), (unsigned long)hold_ms);
    uint32_t t_change = now_ms();

    for (;;) {
        k1.update();
        if (k1.isSingleClicked()) { ESP_LOGI(TAG, "key1 click -> reactKey(ShortL)"); led.reactKey(Led::KeyEvent::ShortL); }
        if (k1.isLongPressed())   { ESP_LOGI(TAG, "key1 long  -> reactKey(LongL)");  led.reactKey(Led::KeyEvent::LongL); }

        const uint32_t now = now_ms();
        if (now - t_change >= hold_ms) {
            t_change = now;
            idx = (idx + 1) % (int)(sizeof(order) / sizeof(order[0]));
            led.setSysEffects(order[idx]);
            ESP_LOGI(TAG, "effect: %s", sys_effect_name(order[idx]));
        }

        led.update();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

#endif

/* ============================ test 3: power ============================ */

#if ORBI_DEBUGGING && ORBI_TEST == 3

static void test_power() {
    PWR pwr(CFG_IIC_B_SDA, CFG_IIC_B_SCL);
    ESP_LOGI(TAG, "pwr begin=%d", (int)pwr.begin());

    for (;;) {
        if (pwr.update()) {
            const PWR::Status &s = pwr.getStatus();
            ESP_LOGI(TAG, "usb=%d chg=%d bat=%d %umV %u%% chg=%.1fmA dis=%.1fmA temp=%.1fC",
                     (int)s.usbin, (int)s.charging, (int)s.battery_present,
                     (unsigned)s.battery_mV, (unsigned)s.battery_percent,
                     s.charge_mA, s.discharge_mA, s.chip_temp_C);

            const PWR::Events &e = pwr.getEvents();
            if (e.usb_plugged)      ESP_LOGW(TAG, "event: usb plugged");
            if (e.usb_unplugged)    ESP_LOGW(TAG, "event: usb unplugged");
            if (e.charge_started)   ESP_LOGW(TAG, "event: charge started");
            if (e.charge_done)      ESP_LOGW(TAG, "event: charge done");
            if (e.low_battery)      ESP_LOGW(TAG, "event: battery low");
            if (e.critical_battery) ESP_LOGW(TAG, "event: battery critical");
            if (e.over_temp)        ESP_LOGW(TAG, "event: over temp");
            pwr.clearEvents();
        } else {
            ESP_LOGE(TAG, "pwr update failed");
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

#endif

/* ============================ test 4: gamma =========================== */

#if ORBI_DEBUGGING && ORBI_TEST == 4

// two charts, so the eye has something to compare against: a grey ramp, which
// shows the gamma curve directly, and the primaries plus white
static const uint8_t CHART_GRAY[10][3] = {
    {   0,   0,   0 }, {  28,  28,  28 }, {  57,  57,  57 }, {  85,  85,  85 },
    { 113, 113, 113 }, { 142, 142, 142 }, { 170, 170, 170 }, { 198, 198, 198 },
    { 227, 227, 227 }, { 255, 255, 255 },
};

static const uint8_t CHART_RGB[10][3] = {
    { 255, 255, 255 }, { 255,   0,   0 }, {   0, 255,   0 }, {   0,   0, 255 },
    { 128, 128, 128 }, { 255, 128,   0 }, { 128, 255,   0 }, {   0, 255, 255 },
    { 255,   0, 255 }, { 128,   0, 128 },
};

// live controls: the long press picks a parameter, the clicks move it
enum class Param : uint8_t { Red, Green, Blue, Gamma, Brightness };
static const char *param_name(Param p) {
    switch (p) {
        case Param::Red:   return "wb red";
        case Param::Green: return "wb green";
        case Param::Blue:  return "wb blue";
        case Param::Gamma: return "gamma";
        case Param::Brightness: return "brightness";
    }
    return "?";
}

static void test_gamma() {
    WS2812 strip(CFG_PIN_WS2812, CFG_WS2812_COUNT);
    ESP_LOGI(TAG, "ws2812 begin=%d", (int)strip.begin());
    strip.setBrightness(30);

    // starting point is the value calibrated earlier, adjust from there
    float gamma = 1.70f;
    uint8_t wb[3] = { 227, 255, 145 };
    int brightness = 60;
    Param param = Param::Brightness;
    int chart = 0;

    strip.setGamma(gamma);
    strip.setWhiteBalance(wb[0], wb[1], wb[2]);
    strip.setBrightness((uint8_t)brightness);

    Key k1((gpio_num_t)CFG_PIN_KEY1);
    Key k2((gpio_num_t)CFG_PIN_KEY2);
    k1.begin();
    k2.begin();

    ESP_LOGI(TAG, "wb=%u/%u/%u gamma=%.2f brightness=%d chart=%s, adjusting %s",
             wb[0], wb[1], wb[2], gamma, brightness, chart ? "rgb" : "gray", param_name(param));
    ESP_LOGI(TAG, "key1 click: +, key2 click: -");
    ESP_LOGI(TAG, "key1 long: next parameter, key2 long: next chart");

    for (;;) {
        k1.update();
        k2.update();

        bool dirty = false;
        const int step = k1.isSingleClicked() ? 1 : (k2.isSingleClicked() ? -1 : 0);

        if (step != 0) {
            if (param == Param::Gamma) {
                gamma += 0.1f * step;
                if (gamma < 1.0f) gamma = 1.0f;
                if (gamma > 4.0f) gamma = 4.0f;
            } else if (param == Param::Brightness) {
                brightness += 5 * step;
                if (brightness < 5) brightness = 5;
                if (brightness > 100) brightness = 100;
                strip.setBrightness((uint8_t)brightness);
            } else {
                // red/green/blue are 0/1/2 in the enum, so they index wb directly
                int v = (int)wb[(int)param] + step * 8;
                if (v < 0) v = 0;
                if (v > 255) v = 255;
                wb[(int)param] = (uint8_t)v;
            }
            dirty = true;
        }

        if (k1.isLongPressed()) { param = (Param)(((int)param + 1) % 5); dirty = true; }
        if (k2.isLongPressed()) { chart = (chart + 1) % 2; dirty = true; }

        if (dirty) {
            strip.setGamma(gamma);
            strip.setWhiteBalance(wb[0], wb[1], wb[2]);
            ESP_LOGI(TAG, "wb=%u/%u/%u gamma=%.2f brightness=%d chart=%s, adjusting %s",
                     wb[0], wb[1], wb[2], gamma, brightness, chart ? "rgb" : "gray", param_name(param));
        }

        const uint8_t (*c)[3] = chart ? CHART_RGB : CHART_GRAY;
        for (uint16_t i = 0; i < CFG_WS2812_COUNT; i++) {
            strip.setColor(i, c[i][0], c[i][1], c[i][2]);
        }
        strip.refresh();

        vTaskDelay(pdMS_TO_TICKS(30));
    }
}

#endif

/* ============================ test 5: tmag ============================ */

#if ORBI_DEBUGGING && ORBI_TEST == 5

static void test_tmag() {
    TMAG3001 s1(CFG_IIC_A_SDA, CFG_IIC_A_SCL, TMAG3001::AddrPin::toGND);
    TMAG3001 s2(CFG_IIC_A_SDA, CFG_IIC_A_SCL, TMAG3001::AddrPin::toVCC);
    TMAG3001 s3(CFG_IIC_B_SDA, CFG_IIC_B_SCL, TMAG3001::AddrPin::toVCC);

    ESP_LOGI(TAG, "tmag1 begin=%d", (int)s1.begin());
    ESP_LOGI(TAG, "tmag2 begin=%d", (int)s2.begin());
    ESP_LOGI(TAG, "tmag3 begin=%d", (int)s3.begin());

    for (;;) {
        if (s1.read() && s2.read() && s3.read()) {
            const TMAG3001::Sample a = s1.getMt();
            const TMAG3001::Sample b = s2.getMt();
            const TMAG3001::Sample c = s3.getMt();
            ESP_LOGI(TAG, "tmag1 %+.3f %+.3f %+.3f  tmag2 %+.3f %+.3f %+.3f  tmag3 %+.3f %+.3f %+.3f  temp %.1f %.1f %.1f",
                     a.x_mT, a.y_mT, a.z_mT,
                     b.x_mT, b.y_mT, b.z_mT,
                     c.x_mT, c.y_mT, c.z_mT,
                     s1.getTemperature(), s2.getTemperature(), s3.getTemperature());
        } else {
            ESP_LOGE(TAG, "tmag read failed");
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

#endif

/* ============================ test 6: full ============================ */

#if ORBI_DEBUGGING && ORBI_TEST == 6

static void test_full() {
    Sys::instance().start();
    vTaskSuspend(nullptr);
}

#endif






extern "C" void app_main(void) {

    esp_log_level_set("NimBLE", ESP_LOG_WARN);
    esp_log_level_set("NIMBLE_HIDD", ESP_LOG_WARN);
    esp_log_level_set("ESP_HID_GAP", ESP_LOG_WARN);
    esp_log_level_set("BLE_INIT", ESP_LOG_WARN);

#if ORBI_DEBUGGING
    ESP_LOGW(TAG, "orbi %s debug build, test %d", ORBI_VERSION, ORBI_TEST);

#if   ORBI_TEST == 1
    test_keys();
#elif ORBI_TEST == 2
    test_leds();
#elif ORBI_TEST == 3
    test_power();
#elif ORBI_TEST == 4
    test_gamma();
#elif ORBI_TEST == 5
    test_tmag();
#elif ORBI_TEST == 6
    test_full();
#else
#error "unknown ORBI_TEST"
#endif

#else
    Sys::instance().start();
    vTaskSuspend(nullptr);
#endif
}
