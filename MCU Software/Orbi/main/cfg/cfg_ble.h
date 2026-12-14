#pragma once

// cfg_ble.h: the ble transport of the config channel.
//            Only moves packets: GATT characteristics in, CfgRW calls out.

#include <cstdint>
#include <cstddef>

#include "config.h"

struct ble_gatt_access_ctxt;

/*** Note ************************************************************************************************************************
 * 
 *  GATT Profile
 *  │
 *  ├── ......
 *  │
 *  └── [Handle: xx] [UUID: 4F524249-4346-4701-8000-000000000001] (Service Decl) —— CfgRW Service
 *      │   Value: None
 *      │
 *      ├── [Handle: xx] [UUID: 0x2803] (Characteristic Decl) —— CFG
 *      │   │   Value: { Target value handle xx, Property Read+Notify, UUID ...0002 }
 *      │   │
 *      │   └── [Handle: xx] [UUID: 4F524249-4346-4701-8000-000000000002] (Characteristic Value)
 *      │       Value: [CfgRW::TransBlob CfgRW::_blob]
 *      │       │
 *      │       └── [Handle: xx] [UUID: 0x2902] (Descriptor - CCCD)
 *      │           Value: [Host write 0x0001 to subscribe]
 *      │
 *      ├── [Handle: xx] [UUID: 0x2803] (Characteristic Decl) —— CFG_WRITE
 *      │   │   Value: { Target value handle xx, Property Write, UUID ...0003 }
 *      │   │
 *      │   └── [Handle: xx] [UUID: ...0003] (Characteristic Value)
 *      │       Value: [Received CfgRW::TransBlob]
 *      │       │
 *      │     ...     ...CCCD   
 * 
 * Characteristics:
 *  CFG        4F524249-4346-4701-8000-000000000002  read + notify  CfgRW::TransBlob
 *  CFG_WRITE  4F524249-4346-4701-8000-000000000003  write          CfgRW::TransBlob
 *  CMD        4F524249-4346-4701-8000-000000000004  write          1 byte: which CMD
 *  CMD_RESP   4F524249-4346-4701-8000-000000000005  read + notify  2 bytes: which CMD + SUCCESS/FAIL
 *  STATUS     4F524249-4346-4701-8000-000000000006  read + notify  32 bytes: RGB state, something else to be updated, reserved
 * 
*********************************************************************************************************************************/

class CfgBle {
    public:
        // Which characteristic the callback is about.
        // NimBLE access callback "ble_gatt_access_fn" uses the fucxing "void *arg" per characteristic
        // so use arg as a unsigned int (CharaID). bad...
        enum class CharaID : uintptr_t {
            Cfg = 0,
            CfgWrite,
            Cmd,
            CmdResp,
            Status
        };

        static CfgBle& instance();

        bool begin();
        bool registerService(); // call before nimble_port_freertos_init()

        void update(); // update STATUS

        static int accessCallback(uint16_t conn_handle, uint16_t attr,
                                  struct ble_gatt_access_ctxt *ctxt, void *arg);

    private:
        // attribute handles
        uint16_t _cfg_handle      = 0x0000;
        uint16_t _status_handle   = 0x0000;
        uint16_t _cmd_resp_handle = 0x0000;

        // connection handles
        uint16_t _subscribed_conn = 0xFFFF; //BLE_HS_CONN_HANDLE_NONE

        uint8_t _last_cmd    = 0; // last command, reported when CMD_RESP is read
        uint8_t _last_result = 0; // and last command result

        bool _handles_resolved = false;

        // helpers
        static int _notify(uint16_t conn_handle, uint16_t handle, const uint8_t *data, uint16_t len);

        void _lookupHandles(); // for read back attr handles after the ble_gatts_start()
        void _sendBlob(uint16_t conn_handle); // send CFG
        void _sendCmdResp(uint16_t conn_handle, uint8_t cmd, uint8_t result); // send CMD_RESP
};
