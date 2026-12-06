#pragma once

#include <cstdint>
#include <array>
#include <string>

namespace orbi::core {

// 设备上报的一帧。
// 当前固件：Report ID 1，14 字节 = [id][X][Y][Z][Rx][Ry][Rz][buttons]，各轴 int16 LE。
struct OrbiFrame
{
    static constexpr int    kAxisCount   = 6;
    static constexpr int    kReportId    = 1;
    static constexpr int    kPacketBytes = 14;
    static constexpr int16_t kLogicalMax = 350;   // 描述符里的逻辑范围 ±350

    using LedColors = std::array<std::array<uint8_t,3>,10>;
    LedColors ledColors = [] {
        LedColors colors{};
        colors.fill({0,224,189});
        return colors;
    }();
    uint8_t  reportId = 0;
    int16_t  axis[kAxisCount] = {0};   // X Y Z Rx Ry Rz
    uint8_t  buttons  = 0;
    uint64_t timestampUs = 0;          // 收到时刻（微秒，单调时钟）

    enum Axis { X = 0, Y, Z, Rx, Ry, Rz };

    // 从 14 字节报文解析。返回 false 表示长度或 report id 不对。
    bool parse(const uint8_t* data, int len);
};

}  // namespace orbi::core
