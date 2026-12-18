#pragma once

#include "device/OrbiFrame.h"

namespace orbi::core {

// 单个轴的调校参数。整套会随配置保存。
struct AxisSettings
{
    static constexpr int minOutputPercent = 100;
    static constexpr int maxOutputPercent = 300;
    static constexpr float defaultDeadzone = 0.03f;
    float deadzone  = defaultDeadzone;   // 0 .. 0.4
    float axisDeadzone[6] = {-1,-1,-1,-1,-1,-1};
    float curve     = 1.00f;   // 0.5 .. 3.0，1.0 = 线性
    float scale[OrbiFrame::kAxisCount]    = {1, 1, 1, 1, 1, 1};
    bool  reversed[OrbiFrame::kAxisCount] = {false, false, false, false, false, false};
    bool extendedOutput[OrbiFrame::kAxisCount] = {};
    int outputPercent[OrbiFrame::kAxisCount] = {200, 200, 200, 200, 200, 200};
    float smooth = 0.30f;      // 0 = 不做低通，1 = 完全跟随上一帧
};

// 原始报文 → 可用输出的处理管线。
//
//   归一化 → 死区 → 曲线 → 缩放 → 反相 → 低通
//
// 顺序不能乱：死区必须在曲线之前，否则小信号会被曲线放大。
class AxisProcessor
{
public:
    void setSettings(const AxisSettings& s) { m_s = s; }
    const AxisSettings& settings() const { return m_s; }

    // 输出以 ±1 为标准满量程，可按轴扩展。
    void process(const OrbiFrame& in, float out[OrbiFrame::kAxisCount]);

    // 清零内部状态（重新连接设备时用）
    void reset();

private:
    AxisSettings m_s;
    float        m_last[OrbiFrame::kAxisCount] = {0};
    bool         m_started = false;
};

}  // namespace orbi::core
