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
//   · 拖拽是「有状态」的 → 按住鼠标键、注入位移、离锚点太远就回收
//   · 按键是离散事件 → 边沿检测
//   · 宏需要时间轴 → 一个按时间排序的待发队列
//   · 默认 enabled = false，避免一启动就抢系统输入
class MappingEngine
{
public:
    void setProfile(const Profile* p);
    const Profile* profile() const { return m_profile; }

    void setEnabled(bool on);
    bool enabled() const { return m_enabled; }

    // 轴映射。dt 为距上一帧的秒数。
    void processAxes(const float axis[OrbiFrame::kAxisCount], double dt,
                     bool applicationNavigation = false);

    // 按键。bits 是 8 位按键位图。
    void processButtons(uint8_t bits);

    // 驱动宏队列。nowUs 用单调时钟微秒。
    void tick(uint64_t nowUs);

    // 速度参数（满推时）
    void setMouseSpeedPps(float v) { m_mouseSpeed = v; }
    void setWheelStepsPps(float v) { m_wheelSteps = v; }
    void setDragSpeedPps(float v)  { m_dragSpeed = v; }
    void setKeyRateHz(float v)     { m_keyRate = v; }
    void setRecycleRadius(int px)  { m_recycleRadius = px; }

    // 释放所有可能按住的键和鼠标键（退出、切配置、切前台应用时调）
    void releaseAll();

    // 有没有拖拽会话正按着（给自检用）
    bool dragging() const;

private:
    void execute(const Action& a);
    void startMacro(const Action& a, uint64_t nowUs);
    uint64_t nowMicros() const;

    // 一次「按住鼠标键拖动」。同一个（键, 修饰, 附加键）组合的轴共用一次会话。
    struct DragSession
    {
        bool     down      = false;
        bool     used      = false;    // 本帧被占用（防止重复分配）
        bool     driven    = false;    // 本帧有轴在推它
        uint8_t  button    = BtnMiddle;
        uint8_t  holdButton = 0xFF;    // 被动模式：用户自己按着的键
        uint8_t  modifiers = ModNone;
        uint16_t holdKey   = 0;
        float    accX      = 0.0f;     // 待注入的像素
        float    accY      = 0.0f;
        int      anchorX   = 0;        // 按下时的光标位置
        int      anchorY   = 0;
        int      travelX   = 0;        // 自锚点起的累计位移
        int      travelY   = 0;
        int      driveFrames = 0;      // 连续被驱动的帧数（防噪声误点击）
        bool     passive   = false;    // 用户自己按着键，我们不代按
    };

    static constexpr int kMaxDragSessions = 4;

    DragSession* sessionFor(const AxisMap& map);
    void beginDrag(DragSession& s);
    void recycleDrag(DragSession& s);
    void endDrag(DragSession& s);

    // 键保持的滞回状态
    struct HoldState
    {
        bool      down = false;
        int       sign = 0;
        KeyStroke pressed{};
    };

    const Profile* m_profile = nullptr;
    bool           m_enabled = false;

    // 轴累积器
    float m_accMouseX = 0.0f;
    float m_accMouseY = 0.0f;
    float m_accWheel  = 0.0f;
    float m_accHWheel = 0.0f;
    uint8_t m_wheelMods  = ModNone;
    uint8_t m_hWheelMods = ModNone;

    float m_mouseSpeed = 1100.0f;   // 满推时的像素/秒
    float m_wheelSteps = 7.0f;      // 满推时的格数/秒
    float m_dragSpeed  = 900.0f;    // 满推时的拖拽像素/秒
    float m_keyRate    = 6.0f;      // 键脉冲次数/秒
    int   m_recycleRadius = 120;

    uint8_t m_prevBits = 0;

    DragSession m_drag[kMaxDragSessions];
    HoldState   m_hold[OrbiFrame::kAxisCount];
    float       m_burstAcc[OrbiFrame::kAxisCount] = {0};

    // 宏队列
    struct Pending { KeyStroke ks; uint64_t atUs; };
    std::deque<Pending> m_queue;
    uint64_t            m_lastMacroEndUs = 0;
};

}  // namespace orbi::core
