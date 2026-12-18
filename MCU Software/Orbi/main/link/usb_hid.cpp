#include "config.h"
#include "usb_hid.h"

#include "cfg_usb.h"

#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tusb.h"

#include "esp_log.h"
#include "esp_mac.h"

#include <cstdio>

#if ORBI_DEBUGGING
static const char *TAG = "usb_hid";

#define USB_I(fmt, ...) ESP_LOGI(TAG, fmt, ##__VA_ARGS__)
#define USB_W(fmt, ...) ESP_LOGW(TAG, fmt, ##__VA_ARGS__)
#define USB_E(fmt, ...) ESP_LOGE(TAG, fmt, ##__VA_ARGS__)
#define USB_V(fmt, ...) ESP_LOGV(TAG, fmt, ##__VA_ARGS__)
#else
#define USB_I(fmt, ...) do {} while (0)
#define USB_W(fmt, ...) do {} while (0)
#define USB_E(fmt, ...) do {} while (0)
#define USB_V(fmt, ...) do {} while (0)
#endif

static void _usbEvent(tinyusb_event_t *event, void *arg);

UsbHid::Descriptors UsbHid::desc = {};

static char _serial[17] = {}; // ORBI + 12 hex digits + \0

UsbHid &UsbHid::instance() {
    static UsbHid usb;
    return usb;
}

bool UsbHid::begin() {
    tinyusb_config_t cfg = TINYUSB_DEFAULT_CONFIG();

    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_BT);
    snprintf(_serial, sizeof(_serial), "ORBI%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    desc.string_desc.serial = _serial;

    cfg.descriptor.device            = reinterpret_cast<const tusb_desc_device_t *>(&desc);
    cfg.descriptor.string            = _string_bundle;
    cfg.descriptor.string_count      = 4;
    cfg.descriptor.full_speed_config = _configuration_bundle;
    cfg.event_cb                     = _usbEvent;

    esp_err_t err = tinyusb_driver_install(&cfg);
    if (err != ESP_OK) {
        USB_E("tinyusb install failed: %s", esp_err_to_name(err));
        return false;
    }

    USB_I("tinyusb installed, waiting for the host");
    return true;
}

void UsbHid::end() {
    tinyusb_driver_uninstall();
    _mounted = false;
}

bool UsbHid::sendReport(const uint8_t *data, uint16_t len) {
    if (!_mounted || data == nullptr) return false;

    // first few sends tell whether the endpoint is actually usable
    static uint16_t sent = 0;
    if (sent < 3) {
        sent++;
        USB_I("report %u sent, ready=%d", (unsigned)sent, (int)tud_hid_ready());
    }

    // report id 1, the host polls once per millisecond
    return tud_hid_report(1, data, len);
}

// tinyusb callbacks

extern "C" uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return hid_report::REPORT_MAP;
}

// invokes when host GET_REPORT
extern "C" uint16_t tud_hid_get_report_cb(uint8_t, uint8_t report_id,
                                          hid_report_type_t report_type,
                                          uint8_t *buffer, uint16_t requested_len) {
    if (report_id != CfgUsb::REPORT_ID || report_type != HID_REPORT_TYPE_FEATURE) return 0;
    return CfgUsb::instance().send(buffer, requested_len);
}

// invokes when host SET_REPORT
extern "C" void tud_hid_set_report_cb(uint8_t, uint8_t report_id,
                                      hid_report_type_t report_type,
                                      uint8_t const *buffer, uint16_t buffer_size) {
    if (report_id != CfgUsb::REPORT_ID || report_type != HID_REPORT_TYPE_FEATURE) return;
    CfgUsb::instance().receive(buffer, buffer_size);
}

// esp_tinyusb owns tud_mount_cb and tud_umount_cb, the driver reports the same
// events through this callback instead
static void _usbEvent(tinyusb_event_t *event, void *) {
    UsbHid &self = UsbHid::instance();

    switch (event->id) {
        case TINYUSB_EVENT_ATTACHED:
            USB_I("host mounted the device");
            self.notifyMounted(true);
            break;
        case TINYUSB_EVENT_DETACHED:
            USB_W("host released the device");
            self.notifyMounted(false);
            break;
        case TINYUSB_EVENT_SUSPENDED:
            USB_W("bus suspended");
            break;
        case TINYUSB_EVENT_RESUMED:
            USB_I("bus resumed");
            break;
        default:
            break;
    }
}
