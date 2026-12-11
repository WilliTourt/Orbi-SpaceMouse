#include "AxisProcessor.h"

#include <algorithm>
#include <cmath>

namespace orbi::core {

namespace {

inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

// 死区重映射：把 [dz,1] 线性拉伸回 [0,1]，避免出现"过了死区突然跳一下"
inline float applyDeadzone(float v, float dz)
{
    const float a = std::fabs(v);
    if (a <= dz)
        return 0.0f;
    const float s = (a - dz) / (1.0f - dz);
    return (v < 0.0f) ? -s : s;
}

}  // namespace

void AxisProcessor::reset()
{
    std::fill(std::begin(m_last), std::end(m_last), 0.0f);
    m_started = false;
}

void AxisProcessor::process(const OrbiFrame& in, float out[OrbiFrame::kAxisCount])
{
    constexpr float kMax = float(OrbiFrame::kLogicalMax);

    for (int i = 0; i < OrbiFrame::kAxisCount; ++i) {
        // 1. 归一化
        float v = clampf(float(in.axis[i]) / kMax, -1.0f, 1.0f);

        // 2. 死区
        v = applyDeadzone(v, clampf(m_s.axisDeadzone[i] >= 0 ? m_s.axisDeadzone[i] : m_s.deadzone, 0.0f, 0.4f));

        // 3. 响应曲线（保号幂）
        const float curve = clampf(m_s.curve, 0.2f, 4.0f);
        if (v != 0.0f && std::fabs(curve - 1.0f) > 1e-4f) {
            const float s = std::copysign(1.0f, v);
            v = s * std::pow(std::fabs(v), curve);
        }

        // 4. 各轴倍率
        v = clampf(v * m_s.scale[i], -1.0f, 1.0f);

        // 5. 反相
        if (m_s.reversed[i])
            v = -v;

        if (m_s.extendedOutput[i])
            v *= std::clamp(m_s.outputPercent[i], AxisSettings::minOutputPercent,
                            AxisSettings::maxOutputPercent) / 100.0f;

        // 6. 一阶低通
        const float a = clampf(m_s.smooth, 0.0f, 0.95f);
        if (!m_started)
            m_last[i] = v;
        else
            m_last[i] = m_last[i] * a + v * (1.0f - a);

        out[i] = m_last[i];
    }

    m_started = true;
}

}  // namespace orbi::core
