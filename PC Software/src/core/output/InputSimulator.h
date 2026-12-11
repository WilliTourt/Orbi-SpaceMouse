#pragma once

#include <cstdint>
#include <string>

namespace orbi::core {

// 修饰键位掩码
enum Modifier : uint8_t
{
    ModNone  = 0,
    ModCtrl  = 1 << 0,
    ModShift = 1 << 1,
    ModAlt   = 1 << 2,
    ModWin   = 1 << 3,
};

// 一次按键动作：扫描码 + 修饰键
struct KeyStroke
{
    uint16_t scancode = 0;          // 硬件扫描码（跨键盘布局稳定）
    bool     extended = false;      // 方向键/小键盘等需要 0xE0 前缀
    uint8_t  modifiers = ModNone;
};

// 鼠标按键
enum MouseBtn : int
{
    BtnLeft = 0,
    BtnRight,
    BtnMiddle,
    BtnX1,
    BtnX2,
};

// 系统级输入注入。
// 所有函数都是同步的，失败返回 false（多半是 UIPI 拦截：目标窗口权限更高）。
class InputSimulator
{
public:
    // 单键按下/抬起
    static bool keyDown(const KeyStroke& ks);
    static bool keyUp(const KeyStroke& ks);

    // 按下再抬起
    static bool tap(const KeyStroke& ks);

    // 相对移动鼠标
    static bool moveMouse(int dx, int dy);

    // 滚轮。delta 以 120 为单位（120 = 一格）
    static bool wheel(int delta);

    // 水平滚轮
    static bool hWheel(int delta);

    static bool mouseDown(MouseBtn b);
    static bool mouseUp(MouseBtn b);
    static bool mouseClick(MouseBtn b);

    // 裸按键：不带修饰键，按住/抬起自己管。
    // 拖拽手势要「先按住空格再拖」时用这个，不要用 tap。
    static bool keyDownRaw(uint16_t usage, bool extended = false);
    static bool keyUpRaw(uint16_t usage, bool extended = false);

    // 修饰键按住 / 抬起（滚轮带 Ctrl、拖拽带 Shift 这类）
    static bool modifierDown(uint8_t modifiers);
    static bool modifierUp(uint8_t modifiers);

    // 鼠标按键当前是否按着（含我们自己注入的）
    static bool isButtonDown(MouseBtn b);

    // 光标位置。拖拽时离锚点太远要挪回来，否则撞屏幕边缘就转不动了。
    static bool cursorPos(int& x, int& y);
    static bool setCursorPos(int x, int y);

    // 常用组合键便捷入口
    static bool tapScancode(uint16_t scancode, uint8_t modifiers = ModNone, bool extended = false);
};

// 扫描码常量（USB HID Usage ID，跟 Set 1 扫描码不同，这里给常用键）。
// 写宏的时候直接用这些，不要用虚拟键码。
namespace scancode
{
constexpr uint16_t Esc       = 0x29;
constexpr uint16_t Enter     = 0x28;
constexpr uint16_t Space     = 0x2C;
constexpr uint16_t Tab       = 0x2B;
constexpr uint16_t Backspace = 0x2A;
constexpr uint16_t Delete    = 0x4C;
constexpr uint16_t Insert    = 0x49;
constexpr uint16_t Home      = 0x4A;
constexpr uint16_t End       = 0x4D;
constexpr uint16_t PageUp    = 0x4B;
constexpr uint16_t PageDown  = 0x4E;
constexpr uint16_t Right     = 0x4F;
constexpr uint16_t Left      = 0x50;
constexpr uint16_t Down      = 0x51;
constexpr uint16_t Up        = 0x52;
constexpr uint16_t F1        = 0x3A;
constexpr uint16_t F2        = 0x3B;
constexpr uint16_t F3        = 0x3C;
constexpr uint16_t F4        = 0x3D;
constexpr uint16_t F5        = 0x3E;
constexpr uint16_t A         = 0x04;
constexpr uint16_t B         = 0x05;
constexpr uint16_t C         = 0x06;
constexpr uint16_t D         = 0x07;
constexpr uint16_t E         = 0x08;
constexpr uint16_t Q         = 0x14;
constexpr uint16_t R         = 0x15;
constexpr uint16_t S         = 0x16;
constexpr uint16_t T         = 0x17;
constexpr uint16_t V         = 0x19;
constexpr uint16_t W         = 0x1A;
constexpr uint16_t X         = 0x1B;
constexpr uint16_t Y         = 0x1C;
constexpr uint16_t Z         = 0x1D;
constexpr uint16_t Num1      = 0x1E;
constexpr uint16_t Num2      = 0x1F;
}  // namespace scancode

}  // namespace orbi::core
