#include "config.h"
#include "cfg_ble.h"

#include "cfg_rw.h"

#include <cstring>

#include "esp_log.h"
#include "esp_timer.h"

#include "host/ble_hs.h"
#include "host/ble_att.h"
#include "host/util/util.h"

#if ORBI_DEBUGGING
static const char *TAG = "CFG BLE";

#define CBLE_I(fmt, ...) ESP_LOGI(TAG, fmt, ##__VA_ARGS__)
#define CBLE_W(fmt, ...) ESP_LOGW(TAG, fmt, ##__VA_ARGS__)
#define CBLE_E(fmt, ...) ESP_LOGE(TAG, fmt, ##__VA_ARGS__)
#define CBLE_V(fmt, ...) ESP_LOGV(TAG, fmt, ##__VA_ARGS__)
#else
#define CBLE_I(fmt, ...) do {} while (0)
#define CBLE_W(fmt, ...) do {} while (0)
#define CBLE_E(fmt, ...) do {} while (0)
#define CBLE_V(fmt, ...) do {} while (0)
#endif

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
// the note on CfgBle::CharaID in the header
static const struct ble_gatt_chr_def CFG_CHRS[] = {
    {
        .uuid         = &UUID_CFG.u,
        .access_cb    = CfgBle::accessCallback,
        .arg          = (void *)CfgBle::CharaID::Cfg,
        .descriptors  = nullptr,
        .flags        = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
        .min_key_size = 0,
        .val_handle   = nullptr,
        .cpfd         = nullptr,
    },
    {
        .uuid         = &UUID_CFG_WRITE.u,
        .access_cb    = CfgBle::accessCallback,
        .arg          = (void *)CfgBle::CharaID::CfgWrite,
        .descriptors  = nullptr,
        .flags        = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC,
        .min_key_size = 0,
        .val_handle   = nullptr,
        .cpfd         = nullptr,
    },
    {
        .uuid         = &UUID_CMD.u,
        .access_cb    = CfgBle::accessCallback,
        .arg          = (void *)CfgBle::CharaID::Cmd,
        .descriptors  = nullptr,
        .flags        = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC,
        .min_key_size = 0,
        .val_handle   = nullptr,
        .cpfd         = nullptr,
    },
    {
        .uuid         = &UUID_CMD_RESP.u,
        .access_cb    = CfgBle::accessCallback,
        .arg          = (void *)CfgBle::CharaID::CmdResp,
        .descriptors  = nullptr,
        .flags        = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ_ENC,
        .min_key_size = 0,
        .val_handle   = nullptr,
        .cpfd         = nullptr,
    },
    {
        .uuid         = &UUID_STATUS.u,
        .access_cb    = CfgBle::accessCallback,
        .arg          = (void *)CfgBle::CharaID::Status,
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

CfgBle& CfgBle::instance() {
    static CfgBle link;
    return link;
}

bool CfgBle::registerService() {
    int rc = ble_gatts_count_cfg(CFG_SVCS);
    if (rc != 0) {
        CBLE_E("count_cfg failed, rc=%d", rc);
        return false;
    }

    rc = ble_gatts_add_svcs(CFG_SVCS);
    if (rc != 0) {
        CBLE_E("add_svcs failed, rc=%d", rc);
        return false;
    }

    CBLE_I("service registered");
    return true;
}

bool CfgBle::begin() {
    CfgRW::instance().begin();
    return true;
}

void CfgBle::_lookupHandles() {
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
        CBLE_I("handles: cfg=%u resp=%u status=%u",
                 (unsigned)_cfg_handle, (unsigned)_cmd_resp_handle, (unsigned)_status_handle);
    }
}

int CfgBle::_notify(uint16_t conn_handle, uint16_t handle, const uint8_t *data, uint16_t len) {
    if (conn_handle == BLE_HS_CONN_HANDLE_NONE || handle == 0 || len == 0) return BLE_HS_EINVAL;

    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, len);
    if (om == nullptr) return BLE_HS_ENOMEM;

    return ble_gatts_notify_custom(conn_handle, handle, om);
}

void CfgBle::_sendBlob(uint16_t conn_handle) {
    _lookupHandles();

    // readBlobChunk rebuilds the snapshot from the live config first
    uint8_t blob[CfgRW::BLOB_LEN] = {};
    const uint16_t blob_len = CfgRW::instance().readBlobChunk(0, blob, sizeof(blob));

    const uint16_t mtu = ble_att_mtu(conn_handle);
    uint16_t chunk = (mtu > (3 + CfgRW::CHUNK_PREFIX)) ? (uint16_t)(mtu - 3 - CfgRW::CHUNK_PREFIX) : 18;
    if (chunk > blob_len) chunk = blob_len;

    uint8_t packet[CfgRW::CHUNK_PREFIX + CfgRW::BLOB_LEN] = {};

    for (uint16_t offset = 0; offset < blob_len; offset += chunk) {
        uint16_t take = chunk;
        if ((uint32_t)offset + take > blob_len) take = (uint16_t)(blob_len - offset);

        CfgRW::put16(packet, offset);
        std::memcpy(packet + CfgRW::CHUNK_PREFIX, blob + offset, take);

        const int rc = _notify(conn_handle, _cfg_handle, packet, (uint16_t)(CfgRW::CHUNK_PREFIX + take));
        if (rc != 0) {
            CBLE_W("blob notify failed at %u, rc=%d", (unsigned)offset, rc);
            return;
        }
    }

    CBLE_I("blob sent, %u chunks of %u", (unsigned)((blob_len + chunk - 1) / chunk), (unsigned)chunk);
}

void CfgBle::_sendCmdResp(uint16_t conn_handle, uint8_t cmd, uint8_t result) {
    _lookupHandles();

    const uint8_t resp[2] = { cmd, result };
    _last_cmd    = resp[0];
    _last_result = resp[1];
    _notify(conn_handle, _cmd_resp_handle, resp, sizeof(resp));
}

/*** GATT access callback *****************************************************/

int CfgBle::accessCallback(uint16_t conn_handle, uint16_t attr,
                           struct ble_gatt_access_ctxt *ctxt, void *arg) {
    CfgBle &self = instance();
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

                    uint8_t buffer[CfgRW::BLOB_LEN] = {};
                    take = CfgRW::instance().readBlobChunk(0, buffer, take);
                    return os_mbuf_append(ctxt->om, buffer, take) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
                }

                case CharaID::CmdResp: {
                    const uint8_t resp[2] = { self._last_cmd, self._last_result };
                    return os_mbuf_append(ctxt->om, resp, sizeof(resp)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
                }

                case CharaID::Status: {
                    CfgRW::instance().refreshStatus();
                    return os_mbuf_append(ctxt->om, CfgRW::instance().status(), CfgRW::STATUS_LEN) == 0
                           ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
                }

                default: return BLE_ATT_ERR_UNLIKELY;
            }
        }

        case BLE_GATT_ACCESS_OP_WRITE_CHR: {
            const uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
            uint8_t buffer[CfgRW::CHUNK_PREFIX + CfgRW::BLOB_LEN] = {};

            if (len > sizeof(buffer)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            if (os_mbuf_copydata(ctxt->om, 0, len, buffer) != 0) return BLE_ATT_ERR_UNLIKELY;

            switch (static_cast<CharaID>(reinterpret_cast<uintptr_t>(arg))) { // see the note on CharaID
                case CharaID::Cmd: {
                    if (len < 1) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;

                    const uint8_t cmd = buffer[0];
                    const CfgRW::CmdResult result = CfgRW::instance().execute(cmd, buffer, len);
                    self._sendCmdResp(conn_handle, cmd, (uint8_t)result);
                    CfgRW::instance().runPending();

                    // reboot and download mode only run once the ack is out

                    // GetConfig is answered by pushing the blob right after the ack
                    if (result == CfgRW::CmdResult::Ok && cmd == (uint8_t)CfgRW::Cmd::GetConfig) {
                        self._sendBlob(conn_handle);
                    }
                    return 0;
                }

                case CharaID::CfgWrite: {
                    if (len < CfgRW::CHUNK_PREFIX) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;

                    const uint16_t offset = CfgRW::get16(buffer);
                    const uint16_t take   = (uint16_t)(len - CfgRW::CHUNK_PREFIX);

                    bool complete = false;
                    const bool ok = CfgRW::instance().writeChunk(offset, buffer + CfgRW::CHUNK_PREFIX, take, complete);

                    if (!ok) {
                        if (complete) self._sendCmdResp(conn_handle, (uint8_t)CfgRW::Cmd::Save, (uint8_t)CfgRW::CmdResult::BadCrc);
                        return BLE_ATT_ERR_UNLIKELY;
                    }
                    if (complete) self._sendCmdResp(conn_handle, (uint8_t)CfgRW::Cmd::Save, (uint8_t)CfgRW::CmdResult::Ok);
                    return 0;
                }

                default: return BLE_ATT_ERR_UNLIKELY;
            }
        }

        default: return BLE_ATT_ERR_UNLIKELY;
    }
}

/*** Periodic status **********************************************************/

void CfgBle::update() {
    _lookupHandles();
    if (!_handles_resolved) return;

    CfgRW::instance().refreshStatus();

    // push it to whoever talked to us last, a failed notify just means nobody
    // subscribed and is ignored
    if (_subscribed_conn != BLE_HS_CONN_HANDLE_NONE) {
        _notify(_subscribed_conn, _status_handle, CfgRW::instance().status(), CfgRW::STATUS_LEN);
    }
}
