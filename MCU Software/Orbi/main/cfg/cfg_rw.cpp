#include "config.h"
#include "cfg_rw.h"

#include <cstring>

#include "ble_hid.h"
#include "usb_hid.h"

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "sys.h"

#if ORBI_DEBUGGING
static const char *TAG = "CFG RW";

#define CRW_I(fmt, ...) ESP_LOGI(TAG, fmt, ##__VA_ARGS__)
#define CRW_W(fmt, ...) ESP_LOGW(TAG, fmt, ##__VA_ARGS__)
#define CRW_E(fmt, ...) ESP_LOGE(TAG, fmt, ##__VA_ARGS__)
#define CRW_V(fmt, ...) ESP_LOGV(TAG, fmt, ##__VA_ARGS__)
#else
#define CRW_I(fmt, ...) do {} while (0)
#define CRW_W(fmt, ...) do {} while (0)
#define CRW_E(fmt, ...) do {} while (0)
#define CRW_V(fmt, ...) do {} while (0)
#endif

/*** Helpers ******************************************************************/

// CRC-16/CCITT-FALSE
uint16_t CfgRW::crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

void CfgRW::put16(uint8_t *at, uint16_t value) {
    at[0] = (uint8_t)(value & 0xFF);
    at[1] = (uint8_t)(value >> 8);
}

uint16_t CfgRW::get16(const uint8_t *at) {
    return (uint16_t)(at[0] | ((uint16_t)at[1] << 8));
}

CfgRW& CfgRW::instance() {
    static CfgRW link;
    return link;
}

void CfgRW::begin() {
    std::memset(&_blob, 0, sizeof(_blob));
    _refreshBlob();
    _rx_next = 0;
}

/*** Blob snapshot ************************************************************/

void CfgRW::_refreshBlob() {
    _blob.magic        = BLOB_MAGIC;
    _blob.protocol_ver = BLOB_PROTOCOL_V;
    _blob.payload_len  = (uint16_t)sizeof(UserConfig);
    std::memcpy(_blob.user_cfg, &Sys::instance().config().get(), sizeof(UserConfig));
    _blob.crc = crc16((const uint8_t *)&_blob, sizeof(TransBlob) - sizeof(uint16_t));
}

uint16_t CfgRW::readBlobChunk(uint16_t offset, uint8_t *out, uint16_t max_len) {
    _refreshBlob();

    if (offset >= BLOB_LEN || max_len == 0) return 0;

    uint16_t take = (uint16_t)(BLOB_LEN - offset);
    if (take > max_len) take = max_len;

    std::memcpy(out, (const uint8_t *)&_blob + offset, take);
    return take;
}

/*** Apply a received blob ****************************************************/

bool CfgRW::writeChunk(uint16_t offset, const uint8_t *data, uint16_t len, bool &complete) {
    complete = false;

    if ((uint32_t)offset + len > BLOB_LEN) {
        CRW_W("chunk overflow, offset %u len %u", (unsigned)offset, (unsigned)len);
        _rx_next = 0;
        return false;
    }
    if (offset != _rx_next) {
        CRW_W("chunk out of order, %u expected %u", (unsigned)offset, (unsigned)_rx_next);
        _rx_next = 0;
        return false;
    }

    std::memcpy(_rx + offset, data, len);
    _rx_next = (uint16_t)(offset + len);

    if (_rx_next < BLOB_LEN) return true;

    _rx_next = 0;
    complete = true;
    return _applyBlob();
}

bool CfgRW::_applyBlob() {
    TransBlob incoming = {};
    std::memcpy(&incoming, _rx, sizeof(incoming));

    if (incoming.magic != BLOB_MAGIC) {
        CRW_W("blob magic mismatch 0x%08x", (unsigned)incoming.magic);
        return false;
    }
    if (incoming.protocol_ver != BLOB_PROTOCOL_V) {
        CRW_W("blob proto %u, expected %u", (unsigned)incoming.protocol_ver, (unsigned)BLOB_PROTOCOL_V);
        return false;
    }
    if (incoming.payload_len != sizeof(UserConfig)) {
        CRW_W("blob payload %u, expected %u", (unsigned)incoming.payload_len, (unsigned)sizeof(UserConfig));
        return false;
    }

    const uint16_t expect = crc16(_rx, sizeof(TransBlob) - sizeof(uint16_t));
    if (incoming.crc != expect) {
        CRW_W("blob crc 0x%04x, expected 0x%04x", (unsigned)incoming.crc, (unsigned)expect);
        return false;
    }

    std::memcpy(&Sys::instance().config().get(), incoming.user_cfg, sizeof(UserConfig));
    Sys::instance().config().save();
    Sys::instance().applyUserConfig();

    _blob = incoming;

    CRW_I("config applied and saved");
    return true;
}

/*** Commands *****************************************************************/

CfgRW::CmdResult CfgRW::execute(uint8_t cmd_byte, const uint8_t *args, uint16_t len) {
    const Cmd cmd = (Cmd)cmd_byte;
    Sys &sys = Sys::instance();

    switch (cmd) {
        case Cmd::GetConfig: {
            // the transport answers by sending the blob
            return CmdResult::Ok;
        }

        case Cmd::ResetDefault: {
            sys.config().reset();
            sys.config().save();
            sys.applyUserConfig();
            std::memcpy(_blob.user_cfg, &sys.config().get(), sizeof(UserConfig));
            CRW_I("config reset to defaults");
            return CmdResult::Ok;
        }

        case Cmd::Save: {
            sys.config().save();
            return CmdResult::Ok;
        }

        case Cmd::Recalibrate: {
            if (!sys.requestRecalibration()) return CmdResult::Busy;
            return CmdResult::Ok;
        }

        case Cmd::OpenPairing: {
            if (UsbHid::instance().isMounted()) return CmdResult::BadState;
            if (len < 3) return CmdResult::BadLength;
            sys.openPairingWindow(get16(args + 1));
            return CmdResult::Ok;
        }

        case Cmd::ClearBonds: {
            if (UsbHid::instance().isMounted()) return CmdResult::BadState;
            BleHid::instance().clearAllBonds();
            return CmdResult::Ok;
        }

        case Cmd::Reboot: {
            CRW_W("reboot requested over cfg link");
            _pending = Pending::Reboot;
            return CmdResult::Ok;
        }

        case Cmd::EnterDownload: {
            CRW_W("PC REQUESTED ENTER DOWNLOAD, GOING TO REBOOT TO DOWNLOAD MODE!");
            _pending = Pending::EnterDownload;
            return CmdResult::Ok;
        }

        default: {
            CRW_W("unknown command 0x%02x", (unsigned)cmd_byte);
            return CmdResult::UnknownCmd;
        }
    }
}

void CfgRW::runPending() {
    const Pending pending = _pending;
    _pending = Pending::None;

    if (pending == Pending::None) return;

    vTaskDelay(pdMS_TO_TICKS(100));
    switch (pending) {
        case Pending::Reboot:        esp_restart(); break;
        case Pending::EnterDownload: Sys::instance().enterUsbDownload(); break;
        default: break;
    }
}

/*** Periodic status **********************************************************/

void CfgRW::refreshStatus() {
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    if ((now_ms - _last_status_ms) < 1000) return;
    _last_status_ms = now_ms;

    Sys &sys = Sys::instance();

    uint8_t flags = 0;
    if (sys.pwr().isUsbIn())      flags |= 0x01; // bit 0
    if (sys.pwr().isCharging())   flags |= 0x02;
    if (BleHid::instance().isEncrypted())  flags |= 0x04;
    if (sys.config().get().calib_valid) flags |= 0x08;
    if (sys.pairingSecondsLeft() != 0)  flags |= 0x10;
    if (BleHid::instance().isSubscribed()) flags |= 0x20;
    if (sys.pwr().isFullyCharged()) flags |= 0x40; // bit 6
    if (UsbHid::instance().isMounted()) flags |= 0x80; // bit 7, reports go over usb

    _status[0] = FW_MAJOR;
    _status[1] = FW_MINOR;
    _status[2] = FW_PATCH;
    _status[3] = (uint8_t)sys.state();
    _status[4] = (uint8_t)sys.led().getStatusEffect();
    _status[5] = (uint8_t)sys.led().getUserEffect().joystick;
    _status[6] = flags;
    _status[7] = sys.pairingSecondsLeft();
    put16(_status + 8, (uint16_t)((esp_timer_get_time() / 1000000 / 60) & 0xFFFF)); // uptime minutes

    // sensor health: how well the model explains the last reading
    const float residual = sys.joystick().getResidual();
    std::memcpy(_status + 10, &residual, sizeof(residual));

    // negotiated connection interval, 0 when there is no link
    _status[14] = (uint8_t)BleHid::instance().getLinkIntervalMs();
    // report period the device is actually using, so the PC can show the real
    // rate instead of guessing
    _status[15] = (uint8_t)sys.reportPeriodMs();

    // currents and voltage
    put16(_status + 16, sys.pwr().getMilliampsCharge());
    put16(_status + 18, sys.pwr().getMilliampsDischarge());
    put16(_status + 20, sys.pwr().getMillivolts());
    _status[22] = sys.pwr().getPercent(); // battery percent, 0..100

    // hardware revision as ascii, "Rev1.1" from 23 to 28
    std::memcpy(_status + 23, HW_REVISION, sizeof(HW_REVISION) - 1);
    for (uint16_t i = 29; i < STATUS_LEN; i++) _status[i] = 0;
}
