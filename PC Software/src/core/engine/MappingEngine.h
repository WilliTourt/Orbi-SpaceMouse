#pragma once

#include "config/Profile.h"
#include "device/OrbiFrame.h"

#include <cstdint>
#include <deque>

namespace orbi::core {

// 把处理好的轴值和按键状态翻译成系统输入。
//
// 设计要点：
//   · 轴是连续量，鼠标/滚轮是增量 → 内部做浮点累积，攒够一个单位才发
//   · 按键是离散事件 → 边沿检测
//   · 宏需要时间轴 → 一个按时间排序的待发队列
//   · 默认 enabled = false，避免一启动就抢系统输入
class MappingEngine
{
public:
    void setProfile(const Profile* p) { m_profile = p; }
    const Profile* profile() const { return m_profile; }

    void setEnabled(bool on);
    bool enabled() const { return m_enabled; }

    // 轴映射。dt 为距上一帧的秒数。
    void processAxes(const float axis[OrbiFrame::kAxisCount], double dt);

    // 按键。bits 是 8 位按键位图。
    void processButtons(uint8_t bits);

    // 驱动宏队列。nowUs 用单调时钟微秒。
    void tick(uint64_t nowUs);

    // 速度参数（像素/秒、格/秒，满推时）
    void setMouseSpeedPps(float v) { m_mouseSpeed = v; }
    void setWheelStepsPps(float v) { m_wheelSteps = v; }

    // 释放所有可能按住的键（退出、切配置时调）
    void releaseAll();

private:
    void execute(const Action& a);
    void startMacro(const Action& a, uint64_t nowUs);
    uint64_t nowMicros() const;

    const Profile* m_profile = nullptr;
    bool           m_enabled = false;

    // 轴累积器（每轴独立，因为输出目标不同）
    float m_accMouseX = 0.0f;
    float m_accMouseY = 0.0f;
    float m_accWheel  = 0.0f;
    float m_accHWheel = 0.0f;

    float m_mouseSpeed = 1100.0f;   // 满推时的像素/秒
    float m_wheelSteps = 7.0f;      // 满推时的格数/秒

    uint8_t m_prevBits = 0;

    // 宏队列
    struct Pending { KeyStroke ks; uint64_t atUs; };
    std::deque<Pending> m_queue;
    uint64_t            m_lastMacroEndUs = 0;

    // 当前按下的按键（用于 releaseAll）
    uint8_t m_heldKeys = 0;
};

}  // namespace orbi::core
