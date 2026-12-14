#pragma once

// cfg_usb.h: the usb transport of the config channel.
//            Feature report 2, 64 bytes, one question one answer.

#include <cstdint>

class CfgUsb {
    public:
        static CfgUsb& instance();

        // host SET_REPORT, 64 bytes
        void receive(const uint8_t *packet, uint16_t len);

        // host GET_REPORT, fills the reply of the last request
        uint16_t send(uint8_t *out, uint16_t max_len);

        static constexpr uint16_t REPORT_ID = 2;
        static constexpr uint16_t PACKET_LEN = 63; // 64 with the report id

        // first byte [0] of the packet the host writes
        enum class HostOp : uint8_t {
            ReadConfig  = 0x01, // [1..2] offset
            WriteConfig = 0x02, // [1..2] offset, [3..63] data
            Command     = 0x03, // [1] cmd, [2..] args (same codes as ble)
            ReadStatus  = 0x04
        };

        // first byte [0] of the packet the host reads
        enum class Reply : uint8_t {
            Config  = 0x81, // [1..2] offset, [3..63] data
            Command = 0x82, // [1] cmd, [2] result
            Status  = 0x83, // [1..32] status snapshot
            Error   = 0x8F  // [1] reason
        };

    private:
        uint8_t _host_reply[PACKET_LEN] = {};
};
