#include "config.h"
#include "cfg_usb.h"

#include <cstring>

#include "cfg_rw.h"

#include "esp_log.h"

#if ORBI_DEBUGGING
static const char *TAG = "CFG USB";

#define CUSB_I(fmt, ...) ESP_LOGI(TAG, fmt, ##__VA_ARGS__)
#define CUSB_W(fmt, ...) ESP_LOGW(TAG, fmt, ##__VA_ARGS__)
#define CUSB_E(fmt, ...) ESP_LOGE(TAG, fmt, ##__VA_ARGS__)
#define CUSB_V(fmt, ...) ESP_LOGV(TAG, fmt, ##__VA_ARGS__)
#else
#define CUSB_I(fmt, ...) do {} while (0)
#define CUSB_W(fmt, ...) do {} while (0)
#define CUSB_E(fmt, ...) do {} while (0)
#define CUSB_V(fmt, ...) do {} while (0)
#endif

CfgUsb& CfgUsb::instance() {
    static CfgUsb link;
    return link;
}

void CfgUsb::receive(const uint8_t *packet, uint16_t len) {
    std::memset(_host_reply, 0, sizeof(_host_reply));

    if (len < 1) {
        _host_reply[0] = (uint8_t)Reply::Error;
        _host_reply[1] = 0x01; // empty packet
        return;
    }

    CfgRW &rw = CfgRW::instance();

    switch ((HostOp)packet[0]) {
        case HostOp::ReadConfig: {
            if (len < 3) {
                _host_reply[0] = (uint8_t)Reply::Error;
                _host_reply[1] = 0x02;
                return;
            }

            const uint16_t offset = CfgRW::get16(packet + 1);
            _host_reply[0] = (uint8_t)Reply::Config;
            CfgRW::put16(_host_reply + 1, offset);
            rw.readBlobChunk(offset, _host_reply + 3, PACKET_LEN - 3);
            return;
        }

        case HostOp::WriteConfig: {
            if (len < 3) {
                _host_reply[0] = (uint8_t)Reply::Error;
                _host_reply[1] = 0x02;
                return;
            }

            const uint16_t offset = CfgRW::get16(packet + 1);
            bool complete = false;
            const bool ok = rw.writeChunk(offset, packet + 3, (uint16_t)(len - 3), complete);

            _host_reply[0] = (uint8_t)Reply::Command;
            _host_reply[1] = packet[0];
            _host_reply[2] = ok ? 0 : 1;
            return;
        }

        case HostOp::Command: {
            if (len < 2) {
                _host_reply[0] = (uint8_t)Reply::Error;
                _host_reply[1] = 0x02;
                return;
            }

            const uint8_t cmd = packet[1];
            const CfgRW::CmdResult result = rw.execute(cmd, packet + 1, (uint16_t)(len - 1));

            _host_reply[0] = (uint8_t)Reply::Command;
            _host_reply[1] = cmd;
            _host_reply[2] = (uint8_t)result;
            return;
        }

        case HostOp::ReadStatus: {
            rw.refreshStatus();

            _host_reply[0] = (uint8_t)Reply::Status;
            std::memcpy(_host_reply + 1, rw.status(), CfgRW::STATUS_LEN);
            return;
        }

        default: {
            CUSB_W("unknown request 0x%02x", (unsigned)packet[0]);
            _host_reply[0] = (uint8_t)Reply::Error;
            _host_reply[1] = 0x03;
            return;
        }
    }
}

uint16_t CfgUsb::send(uint8_t *out, uint16_t max_len) {
    if (max_len > PACKET_LEN) max_len = PACKET_LEN;

    std::memcpy(out, _host_reply, max_len);

    // FW v1.1.7 fix: 
    // reboot and download mode are not run here: if called CfgRW::instance().runPending() from the
    // tinyusb task, will uninstalling the driver from inside its own callback
    // ... causes a deadlock
    // has moved to hidloop

    return max_len;
}
