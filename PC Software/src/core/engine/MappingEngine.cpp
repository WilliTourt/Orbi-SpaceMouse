#include "MappingEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace orbi::core {

uint64_t MappingEngine::nowMicros() const
{
    using namespace std::chrono;
    return uint64_t(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}

void MappingEngine::setEnabled(bool on)
{
    if (m_enabled == on)
        return;
    m_enabled = on;
    if (!on) {
        // 关掉时清干净，避免残留按键/累积量
        m_accMouseX = m_accMouseY = m_accWheel = m_accHWheel = 0.0f;
        m_prevBits = 0;
        m_queue.clear();
        releaseAll();
    }
}

// ------------------------------------------------------------------ 轴

void MappingEngine::processAxes(const float axis[OrbiFrame::kAxisCount], double dt)
{
    if (!m_enabled || !m_profile)
        return;
    if (dt <= 0.0)
        return;
    dt = std::min(dt, 0.1);   // 防止卡顿后一次性爆发

    const Profile& p = *m_profile;

    for (int i = 0; i < OrbiFrame::kAxisCount; ++i) {
        const float v = axis[i];
        if (std::fabs(v) < 1e-4f)
            continue;
        const float gain = p.axisOutScale[i];

        switch (p.axisOutput[i]) {
            case AxisOutput::MouseX:
                m_accMouseX += v * gain * m_mouseSpeed * float(dt);
                break;
            case AxisOutput::MouseY:
                m_accMouseY += v * gain * m_mouseSpeed * float(dt);
                break;
            case AxisOutput::Wheel:
                m_accWheel += v * gain * m_wheelSteps * float(dt);
                break;
            case AxisOutput::HWheel:
                m_accHWheel += v * gain * m_wheelSteps * float(dt);
                break;
            default:
                break;
        }
    }

    // 攒够就发
    int dx = 0, dy = 0;
    if (std::fabs(m_accMouseX) >= 1.0f) {
        dx = int(m_accMouseX);
        m_accMouseX -= float(dx);
    }
    if (std::fabs(m_accMouseY) >= 1.0f) {
        dy = int(m_accMouseY);
        m_accMouseY -= float(dy);
    }
    if (dx || dy)
        InputSimulator::moveMouse(dx, dy);

    if (std::fabs(m_accWheel) >= 1.0f) {
        const int steps = int(m_accWheel);
        m_accWheel -= float(steps);
        InputSimulator::wheel(steps * 120);
    }
    if (std::fabs(m_accHWheel) >= 1.0f) {
        const int steps = int(m_accHWheel);
        m_accHWheel -= float(steps);
        InputSimulator::hWheel(steps * 120);
    }
}

// ------------------------------------------------------------------ 按键

void MappingEngine::processButtons(uint8_t bits)
{
    if (!m_profile)
        return;

    const uint8_t changed = uint8_t(bits ^ m_prevBits);
    if (!changed) {
        m_prevBits = bits;
        return;
    }

    if (!m_enabled) {
        m_prevBits = bits;
        return;
    }

    for (int i = 0; i < 8; ++i) {
        if (!(changed & (1u << i)))
            continue;
        const bool pressed = (bits & (1u << i)) != 0;
        if (!pressed)
            continue;   // 目前只响应按下；长按/抬起以后再加

        const Action& a = m_profile->buttons[i];
        if (a.type == ActionType::None)
            continue;

        if (a.type == ActionType::Macro) {
            startMacro(a, nowMicros());
        } else {
            execute(a);
        }
    }

    m_prevBits = bits;
}

// ------------------------------------------------------------------ 动作

void MappingEngine::execute(const Action& a)
{
    switch (a.type) {
        case ActionType::Key:
            InputSimulator::tap(a.key);
            break;

        case ActionType::MouseClick:
            InputSimulator::mouseClick(static_cast<MouseBtn>(
                std::clamp(a.mouseButton, 0, 4)));
            break;

        case ActionType::WheelBurst: {
            for (int i = 0; i < a.repeat; ++i)
                InputSimulator::wheel(a.wheelDelta);
            break;
        }

        case ActionType::Macro:
            startMacro(a, nowMicros());
            break;

        case ActionType::AppCommand:
            // 预留：给目标窗口 PostMessage(WM_COMMAND)
            break;

        case ActionType::None:
        default:
            break;
    }
}

void MappingEngine::startMacro(const Action& a, uint64_t nowUs)
{
    if (a.macro.empty())
        return;

    const uint64_t base = std::max(nowUs, m_lastMacroEndUs);
    uint64_t t = base;
    const uint64_t gap = uint64_t(std::max(1, a.macroGapMs)) * 1000ull;

    for (const auto& ks : a.macro) {
        m_queue.push_back(Pending{ ks, t });
        t += gap;
    }
    m_lastMacroEndUs = t;
}

void MappingEngine::tick(uint64_t nowUs)
{
    while (!m_queue.empty() && m_queue.front().atUs <= nowUs) {
        const KeyStroke ks = m_queue.front().ks;
        m_queue.pop_front();
        InputSimulator::tap(ks);
    }
}

void MappingEngine::releaseAll()
{
    m_heldKeys = 0;
}

}  // namespace orbi::core
