#include "InputSimulator.h"

#include <windows.h>

#include <vector>

namespace orbi::core {

namespace {

// USB HID Usage ID → Windows 虚拟键码
uint16_t usageToVk(uint16_t u)
{
    switch (u) {
        case 0x04: return 'A'; case 0x05: return 'B'; case 0x06: return 'C';
        case 0x07: return 'D'; case 0x08: return 'E'; case 0x09: return 'F';
        case 0x0A: return 'G'; case 0x0B: return 'H'; case 0x0C: return 'I';
        case 0x0D: return 'J'; case 0x0E: return 'K'; case 0x0F: return 'L';
        case 0x10: return 'M'; case 0x11: return 'N'; case 0x12: return 'O';
        case 0x13: return 'P'; case 0x14: return 'Q'; case 0x15: return 'R';
        case 0x16: return 'S'; case 0x17: return 'T'; case 0x18: return 'U';
        case 0x19: return 'V'; case 0x1A: return 'W'; case 0x1B: return 'X';
        case 0x1C: return 'Y'; case 0x1D: return 'Z';
        case 0x1E: return '1'; case 0x1F: return '2'; case 0x20: return '3';
        case 0x21: return '4'; case 0x22: return '5'; case 0x23: return '6';
        case 0x24: return '7'; case 0x25: return '8'; case 0x26: return '9';
        case 0x27: return '0';
        case 0x28: return VK_RETURN;
        case 0x29: return VK_ESCAPE;
        case 0x2A: return VK_BACK;
        case 0x2B: return VK_TAB;
        case 0x2C: return VK_SPACE;
        case 0x4C: return VK_DELETE;
        case 0x49: return VK_INSERT;
        case 0x4A: return VK_HOME;
        case 0x4D: return VK_END;
        case 0x4B: return VK_PRIOR;
        case 0x4E: return VK_NEXT;
        case 0x4F: return VK_RIGHT;
        case 0x50: return VK_LEFT;
        case 0x51: return VK_DOWN;
        case 0x52: return VK_UP;
        case 0x3A: return VK_F1;  case 0x3B: return VK_F2;
        case 0x3C: return VK_F3;  case 0x3D: return VK_F4;
        case 0x3E: return VK_F5;  case 0x3F: return VK_F6;
        case 0x40: return VK_F7;  case 0x41: return VK_F8;
        case 0x42: return VK_F9;  case 0x43: return VK_F10;
        case 0x44: return VK_F11; case 0x45: return VK_F12;
        default:   return 0;
    }
}

uint16_t vkForModifier(uint8_t mod)
{
    switch (mod) {
        case ModCtrl:  return VK_CONTROL;
        case ModShift: return VK_SHIFT;
        case ModAlt:   return VK_MENU;
        case ModWin:   return VK_LWIN;
        default:       return 0;
    }
}

// 把扫描码翻成 Set 1 扫描码，SendInput 要求这个
uint16_t toScanCode(uint16_t usage, bool& extended)
{
    extended = false;
    const uint16_t vk = usageToVk(usage);
    if (!vk)
        return 0;

    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    if (!sc)
        return 0;

    // 部分键带 0xE0 前缀，MapVirtualKey 已把高位编进去
    if (sc & 0xE000) {
        extended = true;
        sc &= 0xFF;
    }

    switch (vk) {
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
        case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
        case VK_INSERT: case VK_DELETE:
        case VK_RCONTROL: case VK_RMENU:
            extended = true;
            break;
        default:
            break;
    }
    return uint16_t(sc);
}

bool sendInputs(std::vector<INPUT>& in)
{
    if (in.empty())
        return true;
    UINT sent = SendInput(UINT(in.size()), in.data(), sizeof(INPUT));
    return sent == in.size();
}

}  // namespace

bool InputSimulator::keyDown(const KeyStroke& ks)
{
    bool ext = ks.extended;
    uint16_t sc = toScanCode(ks.scancode, ext);
    if (!sc)
        return false;

    std::vector<INPUT> batch;

    // 修饰键先按下
    for (int bit = 0; bit < 4; ++bit) {
        const uint8_t m = uint8_t(1u << bit);
        if (!(ks.modifiers & m))
            continue;
        const uint16_t vk = vkForModifier(m);
        if (!vk)
            continue;

        INPUT i{};
        i.type       = INPUT_KEYBOARD;
        i.ki.wVk     = vk;
        i.ki.wScan   = uint16_t(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        i.ki.dwFlags = 0;
        batch.push_back(i);
    }

    INPUT k{};
    k.type       = INPUT_KEYBOARD;
    k.ki.wScan   = sc;
    k.ki.wVk     = 0;
    k.ki.dwFlags = KEYEVENTF_SCANCODE | (ext ? KEYEVENTF_EXTENDEDKEY : 0);
    batch.push_back(k);

    return sendInputs(batch);
}

bool InputSimulator::keyUp(const KeyStroke& ks)
{
    bool ext = ks.extended;
    uint16_t sc = toScanCode(ks.scancode, ext);
    if (!sc)
        return false;

    std::vector<INPUT> batch;

    INPUT k{};
    k.type       = INPUT_KEYBOARD;
    k.ki.wScan   = sc;
    k.ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP
                 | (ext ? KEYEVENTF_EXTENDEDKEY : 0);
    batch.push_back(k);

    // 修饰键后抬起
    for (int bit = 3; bit >= 0; --bit) {
        const uint8_t m = uint8_t(1u << bit);
        if (!(ks.modifiers & m))
            continue;
        const uint16_t vk = vkForModifier(m);
        if (!vk)
            continue;

        INPUT i{};
        i.type       = INPUT_KEYBOARD;
        i.ki.wVk     = vk;
        i.ki.wScan   = uint16_t(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        i.ki.dwFlags = KEYEVENTF_KEYUP;
        batch.push_back(i);
    }

    return sendInputs(batch);
}

bool InputSimulator::tap(const KeyStroke& ks)
{
    const bool a = keyDown(ks);
    const bool b = keyUp(ks);
    return a && b;
}

bool InputSimulator::tapScancode(uint16_t sc, uint8_t modifiers, bool extended)
{
    return tap(KeyStroke{ sc, extended, modifiers });
}

bool InputSimulator::moveMouse(int dx, int dy)
{
    if (dx == 0 && dy == 0)
        return true;

    INPUT i{};
    i.type       = INPUT_MOUSE;
    i.mi.dx      = dx;
    i.mi.dy      = dy;
    i.mi.dwFlags = MOUSEEVENTF_MOVE;
    std::vector<INPUT> v{ i };
    return sendInputs(v);
}

bool InputSimulator::wheel(int delta)
{
    if (delta == 0)
        return true;

    INPUT i{};
    i.type       = INPUT_MOUSE;
    i.mi.mouseData = DWORD(delta);
    i.mi.dwFlags   = MOUSEEVENTF_WHEEL;
    std::vector<INPUT> v{ i };
    return sendInputs(v);
}

bool InputSimulator::hWheel(int delta)
{
    if (delta == 0)
        return true;

    INPUT i{};
    i.type         = INPUT_MOUSE;
    i.mi.mouseData = DWORD(delta);
    i.mi.dwFlags   = MOUSEEVENTF_HWHEEL;
    std::vector<INPUT> v{ i };
    return sendInputs(v);
}

bool InputSimulator::mouseDown(MouseBtn b)
{
    INPUT i{};
    i.type = INPUT_MOUSE;
    switch (b) {
        case BtnLeft:   i.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;   break;
        case BtnRight:  i.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;  break;
        case BtnMiddle: i.mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN; break;
        case BtnX1:     i.mi.dwFlags = MOUSEEVENTF_XDOWN; i.mi.mouseData = XBUTTON1; break;
        case BtnX2:     i.mi.dwFlags = MOUSEEVENTF_XDOWN; i.mi.mouseData = XBUTTON2; break;
    }
    std::vector<INPUT> v{ i };
    return sendInputs(v);
}

bool InputSimulator::mouseUp(MouseBtn b)
{
    INPUT i{};
    i.type = INPUT_MOUSE;
    switch (b) {
        case BtnLeft:   i.mi.dwFlags = MOUSEEVENTF_LEFTUP;   break;
        case BtnRight:  i.mi.dwFlags = MOUSEEVENTF_RIGHTUP;  break;
        case BtnMiddle: i.mi.dwFlags = MOUSEEVENTF_MIDDLEUP; break;
        case BtnX1:     i.mi.dwFlags = MOUSEEVENTF_XUP; i.mi.mouseData = XBUTTON1; break;
        case BtnX2:     i.mi.dwFlags = MOUSEEVENTF_XUP; i.mi.mouseData = XBUTTON2; break;
    }
    std::vector<INPUT> v{ i };
    return sendInputs(v);
}

bool InputSimulator::mouseClick(MouseBtn b)
{
    return mouseDown(b) && mouseUp(b);
}

bool InputSimulator::keyDownRaw(uint16_t usage, bool extended)
{
    bool ext = extended;
    const uint16_t sc = toScanCode(usage, ext);
    if (!sc)
        return false;

    INPUT k{};
    k.type       = INPUT_KEYBOARD;
    k.ki.wScan   = sc;
    k.ki.dwFlags = KEYEVENTF_SCANCODE | (ext ? KEYEVENTF_EXTENDEDKEY : 0);
    std::vector<INPUT> v{ k };
    return sendInputs(v);
}

bool InputSimulator::keyUpRaw(uint16_t usage, bool extended)
{
    bool ext = extended;
    const uint16_t sc = toScanCode(usage, ext);
    if (!sc)
        return false;

    INPUT k{};
    k.type       = INPUT_KEYBOARD;
    k.ki.wScan   = sc;
    k.ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP
                 | (ext ? KEYEVENTF_EXTENDEDKEY : 0);
    std::vector<INPUT> v{ k };
    return sendInputs(v);
}

bool InputSimulator::modifierDown(uint8_t modifiers)
{
    std::vector<INPUT> batch;
    for (int bit = 0; bit < 4; ++bit) {
        const uint8_t mask = uint8_t(1u << bit);
        if (!(modifiers & mask))
            continue;
        const uint16_t vk = vkForModifier(mask);
        if (!vk)
            continue;
        INPUT i{};
        i.type       = INPUT_KEYBOARD;
        i.ki.wVk     = vk;
        i.ki.wScan   = uint16_t(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        i.ki.dwFlags = 0;
        batch.push_back(i);
    }
    return sendInputs(batch);
}

bool InputSimulator::modifierUp(uint8_t modifiers)
{
    std::vector<INPUT> batch;
    for (int bit = 3; bit >= 0; --bit) {
        const uint8_t mask = uint8_t(1u << bit);
        if (!(modifiers & mask))
            continue;
        const uint16_t vk = vkForModifier(mask);
        if (!vk)
            continue;
        INPUT i{};
        i.type       = INPUT_KEYBOARD;
        i.ki.wVk     = vk;
        i.ki.wScan   = uint16_t(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        i.ki.dwFlags = KEYEVENTF_KEYUP;
        batch.push_back(i);
    }
    return sendInputs(batch);
}

bool InputSimulator::isButtonDown(MouseBtn b)
{
    int key = 0;
    switch (b) {
        case BtnLeft:   key = VK_LBUTTON;  break;
        case BtnRight:  key = VK_RBUTTON;  break;
        case BtnMiddle: key = VK_MBUTTON;  break;
        case BtnX1:     key = VK_XBUTTON1; break;
        case BtnX2:     key = VK_XBUTTON2; break;
        default:        return false;
    }
    return (GetAsyncKeyState(key) & 0x8000) != 0;
}

bool InputSimulator::cursorPos(int& x, int& y)
{
    POINT p{};
    if (!GetCursorPos(&p))
        return false;
    x = p.x;
    y = p.y;
    return true;
}

bool InputSimulator::setCursorPos(int x, int y)
{
    return SetCursorPos(x, y) != FALSE;
}

}  // namespace orbi::core
