#pragma once

#include <cstddef>
#include <cstdint>

#include "config.h"
#include "hid.h"   // hid_report::REPORT_MAP

class UsbHid {
    public:

        static UsbHid &instance();

        bool begin();
        void end();
        bool sendReport(const uint8_t *data, uint16_t len);
        bool isMounted() const { return _mounted; }

        void notifyMounted(bool mounted) { _mounted = mounted; }

    private:

        static constexpr char LANGUAGE_ENGLISH[2] = { 0x09, 0x04 };

        struct Descriptors {
            struct __attribute__((packed)) DeviceDesc {
                uint8_t  bLength            = 0x12;
                uint8_t  bDescriptorType    = 0x01; // device
                uint16_t bcdUSB             = 0x0200;
                uint8_t  bDeviceClass       = 0x00;
                uint8_t  bDeviceSubClass    = 0x00;
                uint8_t  bDeviceProtocol    = 0x00;
                uint8_t  bMaxPacketSize0    = 0x40;
                uint16_t idVendor           = CFG_VENDOR_ID;
                uint16_t idProduct          = CFG_PRODUCT_ID;
                uint16_t bcdDevice          = CFG_HID_PRODUCT_VERSION;
                uint8_t  iManufacturer      = 0x01;
                uint8_t  iProduct           = 0x02;
                uint8_t  iSerialNumber      = 0x03;
                uint8_t  bNumConfigurations = 0x01;
            } device_desc; // NOTE: menuconfig also has these

            struct StringDesc {
                const char* language     = LANGUAGE_ENGLISH;
                const char* manufacturer = CFG_MANUFACTURER_NAME;
                const char* product      = CFG_PRODUCT_NAME;
                const char* serial       = nullptr; // will be MAC
            } string_desc;

            struct __attribute__((packed)) ConfigDesc { // _configuration_bundle[0]
                uint8_t  bLength             = 0x09;
                uint8_t  bDescriptorType     = 0x02; // configuration
                uint16_t wTotalLength        = 0x22; // 34, NOTE: BELOW 4 DESC MUST BE ADDED UP 34
                uint8_t  bNumInterfaces      = 0x01;
                uint8_t  bConfigurationValue = 0x01;
                uint8_t  iConfiguration      = 0x00;
                uint8_t  bmAttributes        = 0x80; // bus powered
                uint8_t  bMaxPower           = 0x4B; // 75*2 mA
            } config_desc;

            struct __attribute__((packed)) InterfaceDesc { // _configuration_bundle[9]
                uint8_t bLength            = 0x09;
                uint8_t bDescriptorType    = 0x04; // interface
                uint8_t bInterfaceNumber   = 0x00;
                uint8_t bAlternateSetting  = 0x00;
                uint8_t bNumEndpoints      = 0x01;
                uint8_t bInterfaceClass    = 0x03; // hid
                uint8_t bInterfaceSubClass = 0x00;
                uint8_t bInterfaceProtocol = 0x00;
                uint8_t iInterface         = 0x00;
            } interface_desc;

            struct __attribute__((packed)) HidDesc { // _configuration_bundle[18]
                uint8_t  bLength               = 0x09;
                uint8_t  bDescriptorType       = 0x21; // hid
                uint16_t bcdHID                = 0x0111;
                uint8_t  bCountryCode          = 0x00;
                uint8_t  bNumDescriptors       = 0x01;
                uint8_t  bDescriptorTypeReport = 0x22; // report
                uint16_t wDescriptorLength     = hid_report::REPORT_MAP_SIZE;
            } hid_desc;

            struct __attribute__((packed)) EndpointDesc { // _configuration_bundle[27]
                uint8_t  bLength          = 0x07;
                uint8_t  bDescriptorType  = 0x05; // endpoint
                uint8_t  bEndpointAddress = 0x81; // in, endpoint 1
                uint8_t  bmAttributes     = 0x03; // interrupt
                uint16_t wMaxPacketSize   = 0x0010; // 16, report is 14 bytes
                uint8_t  bInterval        = 0x01; // 1 ms
            } endpoint_desc;
        };

        bool _mounted = false;
        static Descriptors desc;

        const char** _string_bundle =
            reinterpret_cast<const char**>(&desc.string_desc.language);

        // static constexpr uint8_t configuration_bundle[34]
        const uint8_t* _configuration_bundle =
            reinterpret_cast<const uint8_t*>(&desc.config_desc);
};
