#include "hid.h"

#include "ble_hid.h"
#include "usb_hid.h"

#include <cmath>

HID &HID::instance() {
    static HID hid;
    return hid;
}

bool HID::begin(TransType type) {
    bool ok = false;

    switch (type) {
        case TransType::Ble: ok = BleHid::instance().begin(_cfg); break;
        case TransType::Usb: ok = UsbHid::instance().begin();     break;
        default: return false;
    }

    if (ok) _trans_type = type;
    return ok;
}

bool HID::end(TransType type) {
    switch (type) {
        case TransType::Ble:
            _trans_type = TransType::None;
            return BleHid::instance().end();
        case TransType::Usb:
            // the ble stack stays up
            UsbHid::instance().end();
            if (_trans_type == TransType::Usb) _trans_type = TransType::Ble;
            return true;
        default: return false;
    }
}



// report

void HID::setButton(uint8_t bit, bool triggered) {
    if (bit > 7) return;

    if (triggered) _report.buttons |= static_cast<uint8_t>(1u << bit);
    else           _report.buttons &= static_cast<uint8_t>(~(1u << bit));
}

void HID::setPose(const float pose[6]) {
    if (_cfg == nullptr) return;

    for (int i = 0; i < 6; i++) {
        const float deadzone   = (i < 3) ? _cfg->joystick_deadzone_mm : _cfg->joystick_deadzone_rad;
        const float full_scale = (i < 3) ? _cfg->joystick_full_scale_mm : _cfg->joystick_full_scale_rad;

        _report.pose[i] = _pose2Report(pose[i], deadzone, full_scale);
        if (_cfg->joystick_invert_mask & (1 << i)) _report.pose[i] = -_report.pose[i];
    }
}

bool HID::sendReport() {
    if (_trans_type == TransType::None) {
        _report.buttons = 0;
        return false;
    }

    for (int i = 0; i < 6; i++) { // minor endian
        _report_buf[i * 2] = static_cast<uint8_t>(_report.pose[i] & 0xFF);            // LSB
        _report_buf[i * 2 + 1] = static_cast<uint8_t>((_report.pose[i] >> 8) & 0xFF); // MSB
    }
    _report_buf[12] = _report.buttons;

    // for (int i = 0; i < 6; i++) _report.pose[i] = 0; // no need to clear pose
    _report.buttons = 0; // clear button events

    if (_trans_type == TransType::Usb) {
        return UsbHid::instance().sendReport(_report_buf, sizeof(_report_buf));
    }

    return BleHid::instance().sendReport(_report_buf, sizeof(_report_buf));
}

int16_t HID::_pose2Report(float in, float deadzone, float max) {
    const float absin = fabsf(in);
    if (absin < deadzone || max <= deadzone) return 0;

    float out = HID_LOGICAL_MAXIMUM * ((absin - deadzone) / (max - deadzone));

    // clamp the magnitude
    if (out > HID_LOGICAL_MAXIMUM) out = HID_LOGICAL_MAXIMUM;
    out = (in > 0) ? out : -out;

    return static_cast<int16_t>(out);
}
