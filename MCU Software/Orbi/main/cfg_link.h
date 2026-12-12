#pragma once

// cfg_link.h: handles PC <--> ESP32 configuration R/W &
//             PC -> ESP32 command &
//             ESP32 -> PC command &
//             ESP32 -> PC status messages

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
 *  └── [Handle: xx] [UUID: 4F524249-4346-4701-8000-000000000001] (Service Decl) —— CFGLink Service
 *      │   Value: None
 *      │
 *      ├── [Handle: xx] [UUID: 0x2803] (Characteristic Decl) —— CFG
 *      │   │   Value: { Target value handle xx, Property Read+Notify, UUID ...0002 }
 *      │   │
 *      │   └── [Handle: xx] [UUID: 4F524249-4346-4701-8000-000000000002] (Characteristic Value)
 *      │       Value: [CFGLink::TransBlob CFGLink::_blob]
 *      │       │
 *      │       └── [Handle: xx] [UUID: 0x2902] (Descriptor - CCCD)
 *      │           Value: [Host write 0x0001 to subscribe]
 *      │
 *      ├── [Handle: xx] [UUID: 0x2803] (Characteristic Decl) —— CFG_WRITE
 *      │   │   Value: { Target value handle xx, Property Write, UUID ...0003 }
 *      │   │
 *      │   └── [Handle: xx] [UUID: ...0003] (Characteristic Value)
 *      │       Value: [Received CFGLink::TransBlob]
 *      │       │
 *     ...     ...CCCD   
 * 
 * Characteristics:
 *  CFG        4F524249-4346-4701-8000-000000000002  read + notify  CFGLink::TransBlob
 *  CFG_WRITE  4F524249-4346-4701-8000-000000000003  write          CFGLink::TransBlob
 *  CMD        4F524249-4346-4701-8000-000000000004  write          1 byte: which CMD
 *  CMD_RESP   4F524249-4346-4701-8000-000000000005  read + notify  2 bytes: which CMD + SUCCESS/FAIL
 *  STATUS     4F524249-4346-4701-8000-000000000006  read + notify  32 bytes: RGB state, something else to be updated, reserved
 * 
*********************************************************************************************************************************/


class CFGLink {
    public:

        enum class Cmd : uint8_t {
            GetConfig    = 0x01, // device answers by notifying the blob on CFG
            ResetDefault = 0x02, // factory defaults, saved
            Save         = 0x03, // persist whatever is in memory now
            Recalibrate  = 0x04, // joystick must be at rest
            OpenPairing  = 0x05, // followed by u16 seconds
            ClearBonds   = 0x06, // forget every paired host
            Reboot       = 0x07,
            EnterDownload = 0x08 // reboot into the rom usb download mode
        };

        enum class CmdResp : uint8_t {
            Ok            = 0x00,
            UnknownCmd    = 0x01,
            BadLength     = 0x02,
            BadCrc        = 0x03,
            BadVersion    = 0x04,
            Busy          = 0x05,
            NotEncrypted  = 0x06,
            BadState      = 0x07
        };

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

        static CFGLink& instance();

        bool begin();
        bool registerService(); // call before nimble_port_freertos_init()

        void update(); // update STATUS

        static int accessCallback(uint16_t conn_handle, uint16_t attr,
                                  struct ble_gatt_access_ctxt *ctxt, void *arg);

    private:
        /*** Wire format ******************************************************/

        static constexpr uint32_t BLOB_MAGIC      = 0x4942524F; // 'ORBI' in little endian
        static constexpr uint16_t BLOB_PROTOCOL_V = Config::CFG_VERSION - 6; // format version of the blob
        static constexpr uint16_t CHUNK_PREFIX    = 2; // every chunk starts with a uint16 offset
        static constexpr uint16_t STATUS_LEN      = 32;

        struct TransBlob {
            /* 4 */   uint32_t magic;
            /* 2 */   uint16_t protocol_ver;
            /* 2 */   uint16_t payload_len;

            /* 2 */   uint16_t reserved; // TODO: can be used for status code? R/W tester? anyway reserve this.
            /* 108 */ uint8_t  user_cfg[sizeof(UserConfig)]; // main payload

            /* 2 */   uint16_t crc;
            // TOTAL: 120 bytes
        } _blob;

        // attribute handles
        uint16_t _cfg_handle       = 0x0000;
        uint16_t _status_handle    = 0x0000;
        uint16_t _cmd_resp_handle  = 0x0000;

        // connection handles
        uint16_t _subscribed_conn  = 0xFFFF; //BLE_HS_CONN_HANDLE_NONE

        uint32_t _last_status_ms   = 0;
        uint8_t  _last_cmd    = 0; // last command, reported when CMD_RESP is read
        uint8_t  _last_result = 0; // and last command result
        uint8_t  _status[STATUS_LEN] = {};

        // receive buffer for CFG_WRITE, fed with offset+data chunks
        uint8_t  _rx[sizeof(TransBlob)] = {};
        uint16_t _rx_next = 0;          // where the next chunk must start
        bool     _handles_resolved = false;

        // helpers
        static uint16_t _crc16(const uint8_t *data, size_t len);
        static void     _put16(uint8_t *at, uint16_t value);
        static uint16_t _get16(const uint8_t *at);
        static int      _notify(uint16_t conn_handle, uint16_t handle, const uint8_t *data, uint16_t len);

        void _lookupHandles(); // for read back attr handles after the ble_gatts_start()
        void _sendBlob(uint16_t conn_handle); // send CFG
        void _sendCmdResp(uint16_t conn_handle, Cmd cmd, CmdResp result); // send CMD_RESP
        bool _applyBlob(); // apply the received CFG_WRITE blob, returns true if ok
        void _handleCmd(uint16_t conn_handle, const uint8_t *data, uint16_t len); // handle CMD
};
