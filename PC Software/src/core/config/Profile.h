#pragma once

#include "device/OrbiFrame.h"
#include "output/InputSimulator.h"

#include <string>
#include <vector>

namespace orbi::core {

// ---------------------------------------------------------------- 轴输出目标
//
// 一个轴可以「驱动某个量」，也可以「什么都不做」。
// 拖拽、键保持、键脉冲三种是为了适配那些没有 3D 鼠标接口的软件：
// 它们只认鼠标拖动 / 按键，我们就把六轴翻译成它们认的动作。

enum class AxisOutput
{
    None,          // 这个轴不动
    Passthrough,   // 原样送给 3D 应用（走 TDxInput 兼容层 / 原生 HID）
    MouseX,        // 横向移动鼠标
    MouseY,        // 纵向移动鼠标
    Wheel,         // 垂直滚轮（可带修饰键）
    HWheel,        // 水平滚轮（可带修饰键）
    Drag,          // 按住鼠标键拖动：给 3D 视图做轨道 / 平移
    KeyHold,       // 越过阈值按住不放，回落到滞回值以下松开
    KeyBurst,      // 按速率轻敲
};

// 单个轴怎么输出。
struct AxisMap
{
    AxisOutput kind = AxisOutput::Passthrough;

    float    gain      = 1.0f;        // 额外倍率（可负，等于反向）
    uint8_t  modifiers = ModNone;     // 同时按住的 Ctrl/Shift/Alt/Win
    uint8_t  button    = BtnMiddle;   // Drag 用的鼠标键（我们替用户按）
    uint8_t  holdButton = 0xFF;       // Drag 改成「用户自己按住这个键」：0xFF = 我们代按
    bool     vertical  = false;       // Drag: true = 贡献 dy，false = 贡献 dx
    uint16_t holdKey   = 0;           // Drag 期间额外按住的键（PS 的空格），0 = 不用

    KeyStroke keyPos{};               // KeyHold / KeyBurst 正向
    KeyStroke keyNeg{};               // 负向（scancode = 0 时正负都用 keyPos）
    float     pressThreshold   = 0.35f;
    float     releaseThreshold = 0.15f;
};

// ---------------------------------------------------------------- 动作

enum class ActionType
{
    None,
    Key,          // 按一个键（可带修饰）
    Macro,        // 一串按键
    MouseClick,   // 鼠标点击
    WheelBurst,   // 滚轮连发 N 格
    AppCommand,   // 给目标窗口发 WM_COMMAND（预留）
};

struct Action
{
    ActionType type = ActionType::None;

    // Key
    KeyStroke key;

    // Macro
    std::vector<KeyStroke> macro;
    int macroGapMs = 30;         // 每步之间间隔

    // MouseClick
    int mouseButton = 0;         // 0 左 1 右 2 中

    // WheelBurst
    int wheelDelta = 120;
    int repeat     = 3;
    int delayMs    = 10;

    // AppCommand（预留）
    unsigned int appCommandId = 0;
    std::string  appCommandTarget;
};

// ---------------------------------------------------------------- 配置

// 单个应用（或全局默认）的一份完整配置。
// 不依赖 Qt / JSON 库；序列化在 app 层做。
struct Profile
{
    std::string id;                      // 唯一标识，如 "solidworks"
    std::string name;                    // 显示名
    std::vector<std::string> matchExe;   // 前台进程名，小写，如 "sldworks.exe"

    // 轴处理（AxisProcessor 用）
    float responseCurve = 1.00f;
    float deadzone      = 0.02f;
    float smooth        = 0.30f;

    // 每个轴怎么输出
    AxisMap axis[OrbiFrame::kAxisCount];

    // 输出速度（满推时）
    float dragSpeedPps  = 900.0f;   // 拖拽：像素/秒
    float wheelStepsPps = 6.0f;     // 滚轮：格/秒
    float keyRateHz     = 6.0f;     // 键脉冲：次/秒

    // 拖拽时离锚点超过这个距离就松手挪回锚点，防止撞屏幕边缘
    int recycleRadius = 260;

    // 按键（0..7）
    Action buttons[8];

    // 便捷：按 exe 名匹配
    bool matchesExe(const std::string& exeLower) const;
};

// 内置的几份默认配置。用户没有自定义时的兜底。
namespace profiles {

// 全透传：给 Blender / 原生支持 3D 鼠标的应用
Profile passthrough();

// 通用鼠标：Z 轴滚轮，旋转轴带动鼠标，按键当鼠标键
Profile mouseWheel();

// 空白：什么都不做
Profile blank();

}  // namespace profiles
}  // namespace orbi::core
