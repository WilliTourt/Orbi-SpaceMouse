#include "Profile.h"

#include <algorithm>

namespace orbi::core {

bool Profile::matchesExe(const std::string& exeLower) const
{
    if (exeLower.empty())
        return false;
    for (const auto& e : matchExe) {
        if (e.empty())
            continue;
        if (e == exeLower)
            return true;
        // 允许 "*.exe" 这种前缀
        if (e.size() < exeLower.size() && exeLower.compare(exeLower.size() - e.size(), e.size(), e) == 0)
            return true;
    }
    return false;
}

namespace profiles {

Profile blank()
{
    Profile p;
    p.id   = "blank";
    p.name = "空白";
    for (int i = 0; i < OrbiFrame::kAxisCount; ++i)
        p.axisOutput[i] = AxisOutput::None;
    return p;
}

Profile passthrough()
{
    Profile p;
    p.id   = "passthrough";
    p.name = "原生 3D（透传）";
    p.responseCurve = 1.00f;
    p.deadzone      = 0.02f;
    for (int i = 0; i < OrbiFrame::kAxisCount; ++i) {
        p.axisOutput[i] = AxisOutput::Passthrough;
        p.axisScale[i]  = 1.0f;
    }
    return p;
}

Profile mouseWheel()
{
    Profile p;
    p.id   = "mouse";
    p.name = "通用鼠标";
    p.responseCurve = 1.30f;
    p.deadzone      = 0.04f;
    p.smooth        = 0.45f;

    // X/Y 平移 → 鼠标移动；Z 推近拉远 → 滚轮
    p.axisOutput[OrbiFrame::X]  = AxisOutput::None;
    p.axisOutput[OrbiFrame::Y]  = AxisOutput::None;
    p.axisOutput[OrbiFrame::Z]  = AxisOutput::Wheel;
    p.axisOutScale[OrbiFrame::Z] = 1.0f;

    // 旋转轴先不做默认映射
    p.axisOutput[OrbiFrame::Rx] = AxisOutput::MouseY;
    p.axisOutput[OrbiFrame::Ry] = AxisOutput::MouseX;
    p.axisOutScale[OrbiFrame::Ry] = -1.0f;
    p.axisOutput[OrbiFrame::Rz] = AxisOutput::None;

    // 按键默认：左键 / 右键 / 中键
    p.buttons[0].type = ActionType::MouseClick;
    p.buttons[0].mouseButton = BtnLeft;

    p.buttons[1].type = ActionType::MouseClick;
    p.buttons[1].mouseButton = BtnRight;

    p.buttons[2].type = ActionType::MouseClick;
    p.buttons[2].mouseButton = BtnMiddle;

    // 第 4 个键：Esc
    p.buttons[3].type = ActionType::Key;
    p.buttons[3].key  = KeyStroke{ scancode::Esc };

    // 第 5 个键：退格
    p.buttons[4].type = ActionType::Key;
    p.buttons[4].key  = KeyStroke{ scancode::Backspace };

    // 第 6 个键：Ctrl+Z（撤销），演示带修饰的宏
    p.buttons[5].type = ActionType::Key;
    p.buttons[5].key  = KeyStroke{ scancode::Z, false, ModCtrl };

    return p;
}

}  // namespace profiles
}  // namespace orbi::core
