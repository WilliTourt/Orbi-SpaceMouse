#pragma once

// cfg_rw.h:
// the protocol half of the config channel, to pack/unpack the blob, run commands and check status

#include <cstdint>
#include <cstddef>

#include "config.h"

class CfgRW {

    public:
        enum class Cmd : uint8_t {
            GetConfig     = 0x01, // device answers by notifying the blob on CFG
            ResetDefault  = 0x02, // factory defaults, saved
            Save          = 0x03, // persist whatever is in memory now
            Recalibrate   = 0x04, // joystick must be at rest
            OpenPairing   = 0x05, // followed by u16 seconds
            ClearBonds    = 0x06, // forget every paired host
            Reboot        = 0x07,
            EnterDownload = 0x08  // reboot into the rom usb download mode
        };

        enum class CmdResult : uint8_t {
            Ok            = 0x00,
            UnknownCmd    = 0x01,
            BadLength     = 0x02,
            BadCrc        = 0x03,
            BadVersion    = 0x04,
            Busy          = 0x05,
            NotEncrypted  = 0x06,
            BadState      = 0x07
        };


        struct TransBlob {
            /* 4 */   uint32_t magic;
            /* 2 */   uint16_t protocol_ver;
            /* 2 */   uint16_t payload_len;

            /* 2 */   uint16_t reserved; // TODO: can be used for status code? R/W tester? anyway reserve this.
            /* 108 */ uint8_t  user_cfg[sizeof(UserConfig)]; // main payload

            /* 2 */   uint16_t crc;
            // TOTAL: 120 bytes
        } _blob;

        static constexpr uint16_t STATUS_LEN      = 32;
        static constexpr uint16_t BLOB_LEN = sizeof(TransBlob);
        static constexpr uint16_t CHUNK_PREFIX    = 2; // every chunk starts with a uint16 offset

        static CfgRW& instance();

        void begin(); // fill the snapshot from the live config

        // A plain read: rebuilds the snapshot, then hands out the requested slice
        uint16_t readBlobChunk(uint16_t offset, uint8_t *out, uint16_t max_len);

        // Host writes a chunk of the blob. complete is set when the last byte
        // landed and the blob was applied.
        bool writeChunk(uint16_t offset, const uint8_t *data, uint16_t len, bool &complete);

        // run a command
        CmdResult execute(uint8_t cmd, const uint8_t *args, uint16_t len);
        void runPending();

        void refreshStatus(); // rebuild the status snapshot, call once a second
        const uint8_t *status() const { return _status; }

        static uint16_t crc16(const uint8_t *data, size_t len);
        static void     put16(uint8_t *at, uint16_t value);
        static uint16_t get16(const uint8_t *at);

    private:
        void _refreshBlob(); // rebuild _blob from config
        bool _applyBlob();

        static constexpr uint32_t BLOB_MAGIC      = 0x4942524F; // 'ORBI' in little endian
        static constexpr uint16_t BLOB_PROTOCOL_V = Config::CFG_VERSION - 6; // format version of the blob

        // receive buffer, fed with offset+data chunks
        uint8_t  _rx[BLOB_LEN] = {};
        uint16_t _rx_next = 0;          // where the next chunk must start

        enum class Pending : uint8_t { None, Reboot, EnterDownload };
        Pending  _pending = Pending::None;

        uint32_t _last_status_ms = 0;
        uint8_t  _status[STATUS_LEN] = {};
};
