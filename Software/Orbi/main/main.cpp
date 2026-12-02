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
#include "pwr.h"
#include "sys.h"
#include "tasks.h"

static const char *TAG = "main";

// 1 = keys    (Key1 = IO39, Key2 = IO8)
// 2 = leds    (WS2812 x10 on IO45 + status led on IO10)
// 3 = power   (AXP202 on bus B, read only)
// 4 = full    (Sys state machine, everything together)
#define ORBI_STAGE 4

static inline uint32_t now_ms() { return (uint32_t)(esp_timer_get_time() / 1000); }

/* ============================ stage 1: keys ============================ */

#if ORBI_STAGE == 1

static void stage_keys() {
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

/* ============================ stage 2: leds ============================ */

#if ORBI_STAGE == 2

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

static void stage_leds() {
    Led led;
    ESP_LOGI(TAG, "ws2812 begin=%d", (int)led.begin(CFG_PIN_WS2812, CFG_WS2812_COUNT));
    led.setBrightness(30);
    led.setPlainColor(0, 64, 255);

    Key k1((gpio_num_t)CFG_PIN_KEY1);
    k1.begin();

    const Led::SysEffect order[] = {
        Led::SysEffect::Boot,        Led::SysEffect::Idle,
        Led::SysEffect::ReadyUsrEffect, Led::SysEffect::Calibrating,
        Led::SysEffect::LowBattery,  Led::SysEffect::Charging,
        Led::SysEffect::Error,       Led::SysEffect::Off,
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

/* ============================ stage 3: power ============================ */

#if ORBI_STAGE == 3

static void stage_power() {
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

/* ============================ stage 4: whole =========================== */

#if ORBI_STAGE == 4

static void stage_full() {
    Sys::instance().start();
    vTaskSuspend(nullptr);
}

#endif

/* ============================ stage 5: pin probe ======================= */

#if ORBI_STAGE == 5

static void config_input(int pin, gpio_pullup_t up, gpio_pulldown_t dn) {
    gpio_config_t io = {};
    io.mode = GPIO_MODE_INPUT;
    io.pin_bit_mask = 1ULL << pin;
    io.intr_type = GPIO_INTR_DISABLE;
    io.pull_up_en = up;
    io.pull_down_en = dn;
    gpio_config(&io);
}

// Pins that are not safe to poke: 26..32 are flash, 19/20 are usb.
static bool pin_is_safe(int pin) {
    if (pin < 0 || pin > 48) return false;
    if (pin >= 26 && pin <= 32) return false;
    if (pin == 19 || pin == 20) return false;
    return true;
}

static void stage_probe() {
    const int p = CFG_PIN_KEY2;

    config_input(p, GPIO_PULLUP_ENABLE, GPIO_PULLDOWN_DISABLE);
    vTaskDelay(pdMS_TO_TICKS(50));
    ESP_LOGI(TAG, "io%d pullup   -> %d", p, gpio_get_level((gpio_num_t)p));

    config_input(p, GPIO_PULLUP_DISABLE, GPIO_PULLDOWN_ENABLE);
    vTaskDelay(pdMS_TO_TICKS(50));
    ESP_LOGI(TAG, "io%d pulldown -> %d", p, gpio_get_level((gpio_num_t)p));

    config_input(p, GPIO_PULLUP_DISABLE, GPIO_PULLDOWN_DISABLE);
    vTaskDelay(pdMS_TO_TICKS(50));
    ESP_LOGI(TAG, "io%d floating -> %d", p, gpio_get_level((gpio_num_t)p));

    ESP_LOGI(TAG, "now scan: hold KEY2 down, the pin that drops to 0 is the real one");

    for (;;) {
        char line[160];
        int len = 0;
        for (int pin = 0; pin <= 48; pin++) {
            if (!pin_is_safe(pin)) continue;
            config_input(pin, GPIO_PULLUP_ENABLE, GPIO_PULLDOWN_DISABLE);
            vTaskDelay(pdMS_TO_TICKS(1));
            if (gpio_get_level((gpio_num_t)pin) == 0) {
                len += snprintf(line + len, sizeof(line) - len, "%d ", pin);
                if (len >= (int)sizeof(line) - 8) break;
            }
        }
        if (len == 0) snprintf(line, sizeof(line), "(none)");
        ESP_LOGI(TAG, "low with pullup: %s", line);
        vTaskDelay(pdMS_TO_TICKS(700));
    }
}

#endif

extern "C" void app_main(void) {
    // NimBLE logs every notification, that floods the console at 200 lines/s
    esp_log_level_set("NimBLE", ESP_LOG_WARN);
    esp_log_level_set("NIMBLE_HIDD", ESP_LOG_WARN);
    esp_log_level_set("ESP_HID_GAP", ESP_LOG_WARN);
    esp_log_level_set("BLE_INIT", ESP_LOG_WARN);

    ESP_LOGW(TAG, "orbi %s stage %d", ORBI_VERSION, ORBI_STAGE);

#if   ORBI_STAGE == 1
    stage_keys();
#elif ORBI_STAGE == 2
    stage_leds();
#elif ORBI_STAGE == 3
    stage_power();
#elif ORBI_STAGE == 4
    stage_full();
#elif ORBI_STAGE == 5
    stage_probe();
#else
#error "unknown ORBI_STAGE"
#endif
}
