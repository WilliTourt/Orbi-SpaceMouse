#pragma once

#include "device/OrbiFrame.h"
#include "output/InputSimulator.h"

#include <string>
#include <vector>

namespace orbi::core {

// ---------------------------------------------------------------- 轴输出目标

enum class AxisOutput
{
    None,          // 这个轴不动
    Passthrough,   // 原样送给 3D 应用（走 TDxInput 兼容层 / 原生 HID）
    MouseX,        // 横向移动鼠标
    MouseY,        // 纵向移动鼠标
    Wheel,         // 垂直滚轮
    HWheel,        // 水平滚轮
    KeyVertical,   // 转成上下方向键 / WASD（预留）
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

    // 轴处理
    float responseCurve = 1.00f;
    float deadzone      = 0.02f;
    float smooth        = 0.30f;

    float      axisScale[OrbiFrame::kAxisCount]    = {1, 1, 1, 1, 1, 1};
    bool       axisReversed[OrbiFrame::kAxisCount] = {false, false, false, false, false, false};
    AxisOutput axisOutput[OrbiFrame::kAxisCount]   = {
        AxisOutput::Passthrough, AxisOutput::Passthrough, AxisOutput::Passthrough,
        AxisOutput::Passthrough, AxisOutput::Passthrough, AxisOutput::Passthrough,
    };

    // 每个映射的额外增益（滚轮灵敏度之类）
    float axisOutScale[OrbiFrame::kAxisCount] = {1, 1, 1, 1, 1, 1};

    // 按键（0..7）
    Action buttons[8];

    // 便捷：按 exe 名匹配
    bool matchesExe(const std::string& exeLower) const;
};

// 内置的几份默认配置。用户没有自定义时的兜底。
namespace profiles {

// 全透传：给 Blender / 原生支持 3D 鼠标的应用
Profile passthrough();

// 通用鼠标：Z 轴滚轮，X/Y 平移鼠标，按键当鼠标键
Profile mouseWheel();

// 空白：什么都不做
Profile blank();

}  // namespace profiles

}  // namespace orbi::core
