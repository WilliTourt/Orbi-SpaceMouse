#include "ble_hid.h"
#include "cfg_link.h"

#include <cstring>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "host/ble_hs.h"
#include "host/ble_att.h"
#include "host/util/util.h"

#include "sys.h"

static const char *TAG = "CFG LINK";

/*** Wire constants ************************************************************/

/*** UUIDs ********************************************************************/

/*** Helpers ******************************************************************/

// CRC-16/CCITT-FALSE
uint16_t CFGLink::_crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

void CFGLink::_put16(uint8_t *at, uint16_t value) {
    at[0] = (uint8_t)(value & 0xFF);
    at[1] = (uint8_t)(value >> 8);
}

uint16_t CFGLink::_get16(const uint8_t *at) {
    return (uint16_t)(at[0] | ((uint16_t)at[1] << 8));
}

CFGLink& CFGLink::instance() {
    static CFGLink link;
    return link;
}

/*** Service and characteristic definitions ***********************************/

// 4F524249-4346-4701-8000-00000000000N, N is the characteristic index
#define CFG_UUID(n) BLE_UUID128_INIT(0x##n, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, \
                                     0x01, 0x47, 0x46, 0x43, 0x49, 0x42, 0x52, 0x4F)

static const ble_uuid128_t UUID_SERVICE   = CFG_UUID(01);
static const ble_uuid128_t UUID_CFG       = CFG_UUID(02);
static const ble_uuid128_t UUID_CFG_WRITE = CFG_UUID(03);
static const ble_uuid128_t UUID_CMD       = CFG_UUID(04);
static const ble_uuid128_t UUID_CMD_RESP  = CFG_UUID(05);
static const ble_uuid128_t UUID_STATUS    = CFG_UUID(06);

/*** GATT table ***************************************************************/

// .arg is the only place the callback learns which characteristic was hit, see
// the note on CFGLink::CharaID in the header
static const struct ble_gatt_chr_def CFG_CHRS[] = {
    {
        .uuid         = &UUID_CFG.u,
        .access_cb    = CFGLink::accessCallback,
        .arg          = (void *)CFGLink::CharaID::Cfg,
        .descriptors  = nullptr,
        .flags        = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
        .min_key_size = 0,
        .val_handle   = nullptr,
        .cpfd         = nullptr,
    },
    {
        .uuid         = &UUID_CFG_WRITE.u,
        .access_cb    = CFGLink::accessCallback,
        .arg          = (void *)CFGLink::CharaID::CfgWrite,
        .descriptors  = nullptr,
        .flags        = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC,
        .min_key_size = 0,
        .val_handle   = nullptr,
        .cpfd         = nullptr,
    },
    {
        .uuid         = &UUID_CMD.u,
        .access_cb    = CFGLink::accessCallback,
        .arg          = (void *)CFGLink::CharaID::Cmd,
        .descriptors  = nullptr,
        .flags        = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC,
        .min_key_size = 0,
        .val_handle   = nullptr,
        .cpfd         = nullptr,
    },
    {
        .uuid         = &UUID_CMD_RESP.u,
        .access_cb    = CFGLink::accessCallback,
        .arg          = (void *)CFGLink::CharaID::CmdResp,
        .descriptors  = nullptr,
        .flags        = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
        .min_key_size = 0,
        .val_handle   = nullptr,
        .cpfd         = nullptr,
    },
    {
        .uuid         = &UUID_STATUS.u,
        .access_cb    = CFGLink::accessCallback,
        .arg          = (void *)CFGLink::CharaID::Status,
        .descriptors  = nullptr,
        .flags        = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
        .min_key_size = 0,
        .val_handle   = nullptr,
        .cpfd         = nullptr,
    },
    {}
};

static const struct ble_gatt_svc_def CFG_SVCS[] = {
    {
        .type            = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid            = &UUID_SERVICE.u,
        .includes        = nullptr,
        .characteristics = CFG_CHRS,
    },
    {}
};

/*** Registration *************************************************************/

bool CFGLink::registerService() {
    int rc = ble_gatts_count_cfg(CFG_SVCS);
    if (rc != 0) {
        ESP_LOGE(TAG, "count_cfg failed, rc=%d", rc);
        return false;
    }

    rc = ble_gatts_add_svcs(CFG_SVCS);
    if (rc != 0) {
        ESP_LOGE(TAG, "add_svcs failed, rc=%d", rc);
        return false;
    }

    ESP_LOGI(TAG, "service registered");
    return true;
}



bool CFGLink::begin() {
    std::memset(&_blob, 0, sizeof(_blob));

    _blob.magic        = BLOB_MAGIC;
    _blob.protocol_ver = BLOB_PROTOCOL_V;
    _blob.payload_len  = (uint16_t)sizeof(UserConfig);
    std::memcpy(_blob.user_cfg, &Sys::instance().config().get(), sizeof(UserConfig));

    _rx_next = 0;
    return true;
}

void CFGLink::_lookupHandles() {
    if (_handles_resolved) return;

    uint16_t value_handle = 0;
    if (ble_gatts_find_chr(&UUID_SERVICE.u, &UUID_CFG.u, nullptr, &value_handle) == 0) {
        _cfg_handle = value_handle;
    }
    if (ble_gatts_find_chr(&UUID_SERVICE.u, &UUID_CMD_RESP.u, nullptr, &value_handle) == 0) {
        _cmd_resp_handle = value_handle;
    }
    if (ble_gatts_find_chr(&UUID_SERVICE.u, &UUID_STATUS.u, nullptr, &value_handle) == 0) {
        _status_handle = value_handle;
    }

    _handles_resolved = (_cfg_handle != 0 && _status_handle != 0 && _cmd_resp_handle != 0);
    if (_handles_resolved) {
        ESP_LOGI(TAG, "handles: cfg=%u resp=%u status=%u",
                 (unsigned)_cfg_handle, (unsigned)_cmd_resp_handle, (unsigned)_status_handle);
    }
}



int CFGLink::_notify(uint16_t conn_handle, uint16_t handle, const uint8_t *data, uint16_t len) {
    if (conn_handle == BLE_HS_CONN_HANDLE_NONE || handle == 0 || len == 0) return BLE_HS_EINVAL;

    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, len);
    if (om == nullptr) return BLE_HS_ENOMEM;

    return ble_gatts_notify_custom(conn_handle, handle, om);
}

void CFGLink::_sendBlob(uint16_t conn_handle) {
    _lookupHandles();

    // rebuild the snapshot from the live config, so a read right after a write
    // returns the new values and the crc always matches the payload
    _blob.magic        = BLOB_MAGIC;
    _blob.protocol_ver = BLOB_PROTOCOL_V;
    _blob.payload_len  = (uint16_t)sizeof(UserConfig);
    std::memcpy(_blob.user_cfg, &Sys::instance().config().get(), sizeof(UserConfig));
    _blob.crc = _crc16((const uint8_t *)&_blob, sizeof(TransBlob) - sizeof(uint16_t));

    const uint16_t mtu = ble_att_mtu(conn_handle);
    uint16_t chunk = (mtu > (3 + CHUNK_PREFIX)) ? (uint16_t)(mtu - 3 - CHUNK_PREFIX) : 18;
    if (chunk > sizeof(TransBlob)) chunk = (uint16_t)sizeof(TransBlob);

    uint8_t packet[CHUNK_PREFIX + sizeof(TransBlob)] = {};
    const uint8_t *blob = (const uint8_t *)&_blob;

    for (uint16_t offset = 0; offset < sizeof(TransBlob); offset += chunk) {
        uint16_t take = chunk;
        if ((uint32_t)offset + take > sizeof(TransBlob)) take = (uint16_t)(sizeof(TransBlob) - offset);

        _put16(packet, offset);
        std::memcpy(packet + CHUNK_PREFIX, blob + offset, take);

        const int rc = _notify(conn_handle, _cfg_handle, packet, (uint16_t)(CHUNK_PREFIX + take));
        if (rc != 0) {
            ESP_LOGW(TAG, "blob notify failed at %u, rc=%d", (unsigned)offset, rc);
            return;
        }
    }

    ESP_LOGI(TAG, "blob sent, %u chunks of %u", (unsigned)((sizeof(TransBlob) + chunk - 1) / chunk), (unsigned)chunk);
}

void CFGLink::_sendCmdResp(uint16_t conn_handle, Cmd cmd, CmdResp result) {
    _lookupHandles();

    const uint8_t resp[2] = { (uint8_t)cmd, (uint8_t)result };
    _last_cmd    = resp[0];
    _last_result = resp[1];
    _notify(conn_handle, _cmd_resp_handle, resp, sizeof(resp));
}

/*** Apply a received blob ****************************************************/

bool CFGLink::_applyBlob() {
    TransBlob incoming = {};
    std::memcpy(&incoming, _rx, sizeof(incoming));

    if (incoming.magic != BLOB_MAGIC) {
        ESP_LOGW(TAG, "blob magic mismatch 0x%08x", (unsigned)incoming.magic);
        return false;
    }
    if (incoming.protocol_ver != BLOB_PROTOCOL_V) {
        ESP_LOGW(TAG, "blob proto %u, expected %u", (unsigned)incoming.protocol_ver, (unsigned)BLOB_PROTOCOL_V);
        return false;
    }
    if (incoming.payload_len != sizeof(UserConfig)) {
        ESP_LOGW(TAG, "blob payload %u, expected %u", (unsigned)incoming.payload_len, (unsigned)sizeof(UserConfig));
        return false;
    }

    const uint16_t expect = _crc16(_rx, sizeof(TransBlob) - sizeof(uint16_t));
    if (incoming.crc != expect) {
        ESP_LOGW(TAG, "blob crc 0x%04x, expected 0x%04x", (unsigned)incoming.crc, (unsigned)expect);
        return false;
    }

    std::memcpy(&Sys::instance().config().get(), incoming.user_cfg, sizeof(UserConfig));
    Sys::instance().config().save();
    Sys::instance().applyUserConfig();

    _blob = incoming;

    ESP_LOGI(TAG, "config applied and saved");
    return true;
}

/*** Commands *****************************************************************/

void CFGLink::_handleCmd(uint16_t conn_handle, const uint8_t *data, uint16_t len) {
    if (len < 1) {
        _sendCmdResp(conn_handle, (Cmd)0, CmdResp::BadLength);
        return;
    }

    const Cmd cmd = (Cmd)data[0];
    Sys &sys = Sys::instance();

    switch (cmd) {
        case Cmd::GetConfig: {
            _sendCmdResp(conn_handle, cmd, CmdResp::Ok);
            _sendBlob(conn_handle);
            return;
        }

        case Cmd::ResetDefault: {
            sys.config().reset();
            sys.config().save();
            sys.applyUserConfig();
            std::memcpy(_blob.user_cfg, &sys.config().get(), sizeof(UserConfig));
            ESP_LOGI(TAG, "config reset to defaults");
            _sendCmdResp(conn_handle, cmd, CmdResp::Ok);
            return;
        }

        case Cmd::Save: {
            sys.config().save();
            _sendCmdResp(conn_handle, cmd, CmdResp::Ok);
            return;
        }

        case Cmd::Recalibrate: {
            if (!sys.requestRecalibration()) {
                _sendCmdResp(conn_handle, cmd, CmdResp::Busy);
                return;
            }
            _sendCmdResp(conn_handle, cmd, CmdResp::Ok);
            return;
        }

        case Cmd::OpenPairing: {
            if (len < 3) {
                _sendCmdResp(conn_handle, cmd, CmdResp::BadLength);
                return;
            }
            sys.openPairingWindow(_get16(data + 1));
            _sendCmdResp(conn_handle, cmd, CmdResp::Ok);
            return;
        }

        case Cmd::ClearBonds: {
            BleHid::instance().clearAllBonds();
            _sendCmdResp(conn_handle, cmd, CmdResp::Ok);
            return;
        }

        case Cmd::Reboot: {
            _sendCmdResp(conn_handle, cmd, CmdResp::Ok);
            ESP_LOGW(TAG, "reboot requested over cfg link");
            esp_restart();
            return;
        }

        case Cmd::EnterDownload: {
            _sendCmdResp(conn_handle, cmd, CmdResp::Ok);
            ESP_LOGW(TAG, "PC REQUESTED ENTER DOWNLOAD, GOING TO REBOOT TO DOWNLOAD MODE!");
            sys.enterUsbDownload();
            return;
        }

        default: {
            ESP_LOGW(TAG, "unknown command 0x%02x", (unsigned)data[0]);
            _sendCmdResp(conn_handle, cmd, CmdResp::UnknownCmd);
            return;
        }
    }
}

/*** GATT access callback *****************************************************/

int CFGLink::accessCallback(uint16_t conn_handle, uint16_t attr,
                             struct ble_gatt_access_ctxt *ctxt, void *arg) {
    CFGLink &self = instance();
    if (conn_handle != BLE_HS_CONN_HANDLE_NONE) self._subscribed_conn = conn_handle;

    switch (ctxt->op) {
        case BLE_GATT_ACCESS_OP_READ_CHR: {
            // unpack the id that was stored in .arg at registration time
            switch (static_cast<CharaID>(reinterpret_cast<uintptr_t>(arg))) {
                case CharaID::Cfg: {
                    // the blob is normally pulled with the GetConfig command,
                    // a plain read only returns the first chunk
                    const uint16_t mtu = ble_att_mtu(conn_handle);
                    uint16_t take = (mtu > 1) ? (uint16_t)(mtu - 1) : 20;
                    if (take > sizeof(TransBlob)) take = (uint16_t)sizeof(TransBlob);
                    return os_mbuf_append(ctxt->om, &self._blob, take) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
                }

                case CharaID::CmdResp: {
                    const uint8_t resp[2] = { self._last_cmd, self._last_result };
                    return os_mbuf_append(ctxt->om, resp, sizeof(resp)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
                }

                case CharaID::Status: {
                    self.update();
                    return os_mbuf_append(ctxt->om, self._status, STATUS_LEN) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
                }

                default: return BLE_ATT_ERR_UNLIKELY;
            }
        }

        case BLE_GATT_ACCESS_OP_WRITE_CHR: {
            const uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
            uint8_t buffer[CHUNK_PREFIX + sizeof(TransBlob)] = {};
            
            if (len > sizeof(buffer)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            if (os_mbuf_copydata(ctxt->om, 0, len, buffer) != 0) return BLE_ATT_ERR_UNLIKELY;

            switch (static_cast<CharaID>(reinterpret_cast<uintptr_t>(arg))) { // see the note on CharaID
                case CharaID::Cmd:
                    self._handleCmd(conn_handle, buffer, len);
                    return 0;

                case CharaID::CfgWrite: {
                    if (len < CHUNK_PREFIX) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;

                    const uint16_t offset = _get16(buffer);
                    const uint16_t take   = (uint16_t)(len - CHUNK_PREFIX);
                    if ((uint32_t)offset + take > sizeof(TransBlob)) {
                        ESP_LOGW(TAG, "chunk overflow, offset %u len %u", (unsigned)offset, (unsigned)take);
                        self._rx_next = 0;
                        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
                    }
                    if (offset != self._rx_next) {
                        ESP_LOGW(TAG, "chunk out of order, %u expected %u", (unsigned)offset, (unsigned)self._rx_next);
                        self._rx_next = 0;
                        return BLE_ATT_ERR_UNLIKELY;
                    }

                    std::memcpy(self._rx + offset, buffer + CHUNK_PREFIX, take);
                    self._rx_next = (uint16_t)(offset + take);

                    if (self._rx_next >= sizeof(TransBlob)) {
                        self._rx_next = 0;
                        const bool ok = self._applyBlob();
                        self._sendCmdResp(conn_handle, (Cmd)0, ok ? CmdResp::Ok : CmdResp::BadCrc);
                    }
                    return 0;
                }

                default: return BLE_ATT_ERR_UNLIKELY;
            }
        }

        default: return BLE_ATT_ERR_UNLIKELY;
    }
}

/*** Periodic status **********************************************************/

void CFGLink::update() {
    _lookupHandles();
    if (!_handles_resolved) return;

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

    _status[0] = FW_MAJOR;
    _status[1] = FW_MINOR;
    _status[2] = FW_PATCH;
    _status[3] = (uint8_t)sys.state();
    _status[4] = (uint8_t)sys.led().getStatusEffect();
    _status[5] = (uint8_t)sys.led().getUserEffect().joystick;
    _status[6] = flags;
    _status[7] = sys.pairingSecondsLeft();
    _put16(_status + 8, (uint16_t)((esp_timer_get_time() / 1000000 / 60) & 0xFFFF)); // uptime minutes

    // sensor health: how well the model explains the last reading
    const float residual = sys.joystick().getResidual();
    std::memcpy(_status + 10, &residual, sizeof(residual));

    // negotiated connection interval, 0 when there is no link
    _status[14] = (uint8_t)BleHid::instance().getLinkIntervalMs();
    // report period the device is actually using, so the PC can show the real
    // rate instead of guessing
    _status[15] = (uint8_t)sys.reportPeriodMs();

    // currents and voltage
    _put16(_status + 16, sys.pwr().getMilliampsCharge());
    _put16(_status + 18, sys.pwr().getMilliampsDischarge());
    _put16(_status + 20, sys.pwr().getMillivolts());
    for (uint16_t i = 22; i < STATUS_LEN; i++) _status[i] = 0;// the rest of the block is reserved

    // push it to whoever talked to us last, a failed notify just means nobody
    // subscribed and is ignored
    if (_subscribed_conn != BLE_HS_CONN_HANDLE_NONE) {
        _notify(_subscribed_conn, _status_handle, _status, STATUS_LEN);
    }
}
