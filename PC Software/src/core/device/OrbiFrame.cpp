#include "OrbiFrame.h"

#include <chrono>
#include <cstring>

namespace orbi::core {

namespace {
uint64_t nowMicros()
{
    // steady_clock 是单调的，不受系统时间调整影响
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}
}  // namespace

bool OrbiFrame::parse(const uint8_t* data, int len)
{
    if (!data || len < kPacketBytes)
        return false;
    if (data[0] != kReportId)
        return false;

    reportId = data[0];

    // 六轴：从第 1 字节开始，小端 int16
    std::memcpy(axis, data + 1, sizeof(int16_t) * kAxisCount);

    // Optional extension: "ORGB", then RGB0..RGB9, three sRGB bytes each.
    if (len >= kPacketBytes + 34 && std::memcmp(data+kPacketBytes,"ORGB",4)==0) {
        for (size_t i=0; i<ledColors.size(); ++i)
            std::memcpy(ledColors[i].data(), data+kPacketBytes+4+3*i, 3);
    }
    buttons     = data[13];
    timestampUs = nowMicros();
    return true;
}

}  // namespace orbi::core
