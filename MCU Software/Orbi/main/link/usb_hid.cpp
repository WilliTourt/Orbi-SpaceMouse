#include "usb_hid.h"

#include "tusb.h"

#include "esp_log.h"

static const char *TAG = "usb_hid";

const UsbHid::Descriptors UsbHid::desc = {};

UsbHid &UsbHid::instance() {
    static UsbHid usb;
    return usb;
}

bool UsbHid::begin() {
    tinyusb_config_t cfg = TINYUSB_DEFAULT_CONFIG();
    cfg.descriptor.device            = nullptr; // to use menuconfig val
    cfg.descriptor.full_speed_config = _configuration_bundle;

    esp_err_t err = tinyusb_driver_install(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "tinyusb install failed: %s", esp_err_to_name(err));
        return false;
    }

    ESP_LOGI(TAG, "tinyusb installed, waiting for the host");
    return true;
}

void UsbHid::end() {
    tinyusb_driver_uninstall();
    _mounted = false;
}

bool UsbHid::sendReport(const uint8_t *data, uint16_t len) {
    if (!_mounted || data == nullptr) return false;

    // report id 1, the host polls once per millisecond
    return tud_hid_report(1, data, len);
}

// tinyusb callbacks

extern "C" uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return hid_report::REPORT_MAP;
}

extern "C" uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                                          hid_report_type_t report_type,
                                          uint8_t *buffer, uint16_t requested_len) {
    (void)instance; (void)report_id; (void)report_type; (void)buffer; (void)requested_len;
    return 0;
}

extern "C" void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                                      hid_report_type_t report_type,
                                      uint8_t const *buffer, uint16_t buffer_size) {
    (void)instance; (void)report_id; (void)report_type; (void)buffer; (void)buffer_size;
}

extern "C" void tud_mount_cb(void) {
    ESP_LOGI(TAG, "host mounted the device");
    UsbHid::instance().notifyMounted(true);
}

extern "C" void tud_umount_cb(void) {
    ESP_LOGW(TAG, "host released the device");
    UsbHid::instance().notifyMounted(false);
}
