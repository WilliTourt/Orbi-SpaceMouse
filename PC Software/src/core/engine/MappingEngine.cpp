#include "MappingEngine.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace orbi::core {

namespace {

// 低于这个量就不算「在推」，否则滤波尾巴会让拖拽永远松不开
constexpr float kDriveThreshold = 0.03f;

// 拖拽要按鼠标键，噪声尖峰会让它「点一下」——所以起手阈值更高，
// 而且必须连续几帧都在推才开始按。
constexpr float kDragStartThreshold = 0.08f;
constexpr float kDragKeepThreshold  = 0.04f;
constexpr int   kDragStartFrames    = 3;

}  // namespace

uint64_t MappingEngine::nowMicros() const
{
    using namespace std::chrono;
    return uint64_t(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}

void MappingEngine::setProfile(const Profile* p)
{
    if (m_profile == p)
        return;
    releaseAll();
    m_profile = p;
}

void MappingEngine::setEnabled(bool on)
{
    if (m_enabled == on)
        return;
    m_enabled = on;
    if (!on) {
        // 关掉时清干净，避免残留按键/累积量/按住的鼠标键
        releaseAll();
    }
}

bool MappingEngine::dragging() const
{
    for (const auto& s : m_drag)
        if (s.down)
            return true;
    return false;
}

void MappingEngine::releaseAll()
{
    for (auto& s : m_drag) {
        if (s.down)
            endDrag(s);
        s.used   = false;
        s.driven = false;
        s.driveFrames = 0;
        s.accX = s.accY = 0.0f;
    }

    for (auto& h : m_hold) {
        if (h.down) {
            InputSimulator::keyUp(h.pressed);
            h.down = false;
            h.sign = 0;
        }
    }
    for (float& acc : m_burstAcc)
        acc = 0.0f;

    m_accMouseX = m_accMouseY = m_accWheel = m_accHWheel = 0.0f;
    m_wheelMods = m_hWheelMods = ModNone;
}

// ------------------------------------------------------------------ 拖拽会话

MappingEngine::DragSession* MappingEngine::sessionFor(const AxisMap& map)
{
    const bool passive = (map.holdButton != 0xFF);
    const uint8_t button = passive ? 0xFF : map.button;

    for (auto& s : m_drag) {
        if ((s.down || s.used) && s.button == button && s.holdButton == map.holdButton &&
            s.modifiers == map.modifiers
            && s.holdKey == map.holdKey)
            return &s;
    }
    for (auto& s : m_drag) {
        if (!s.down && !s.used) {
            s = DragSession{};
            s.button     = button;
            s.modifiers  = map.modifiers;
            s.holdKey    = map.holdKey;
            s.holdButton = map.holdButton;
            s.passive    = passive;
            s.used       = true;
            return &s;
        }
    }
    return nullptr;
}

void MappingEngine::beginDrag(DragSession& s)
{
    if (s.passive) {
        // 用户自己按着键：我们只记锚点，不代按、不挪光标
        int x = 0, y = 0;
        if (!InputSimulator::cursorPos(x, y))
            return;
        s.anchorX = x;
        s.anchorY = y;
        s.travelX = 0;
        s.travelY = 0;
        s.down = true;
        return;
    }

    // 锚点放在前台窗口的客户区中心：3D 视图一般在中间，
    // 这样拖久了光标也不会一路飘到画布外面去
    int x = 0, y = 0;
    bool haveAnchor = false;

    if (HWND foreground = GetForegroundWindow()) {
        RECT client{};
        if (GetClientRect(foreground, &client)) {
            POINT center{ (client.left + client.right) / 2, (client.top + client.bottom) / 2 };
            if (ClientToScreen(foreground, &center)) {
                x = center.x;
                y = center.y;
                haveAnchor = true;
            }
        }
    }
    if (!haveAnchor && !InputSimulator::cursorPos(x, y)) {
        x = 0;
        y = 0;
    }

    InputSimulator::setCursorPos(x, y);

    s.anchorX = x;
    s.anchorY = y;
    s.travelX = 0;
    s.travelY = 0;

    if (s.modifiers)
        InputSimulator::modifierDown(s.modifiers);
    if (s.holdKey)
        InputSimulator::keyDownRaw(s.holdKey);
    InputSimulator::mouseDown(MouseBtn(s.button));
    s.down = true;
}

// 撞屏幕边缘前把光标挪回锚点：先松鼠标键（此时移动不算拖），挪回去，再按下。
// 被动模式下键是用户按着的，挪光标会让画面跳，所以直接不做。
void MappingEngine::recycleDrag(DragSession& s)
{
    if (s.passive) {
        s.travelX = 0;
        s.travelY = 0;
        return;
    }

    InputSimulator::mouseUp(MouseBtn(s.button));
    InputSimulator::setCursorPos(s.anchorX, s.anchorY);
    InputSimulator::mouseDown(MouseBtn(s.button));
    s.travelX = 0;
    s.travelY = 0;
}

void MappingEngine::endDrag(DragSession& s)
{
    if (!s.passive) {
        InputSimulator::mouseUp(MouseBtn(s.button));
        if (s.holdKey)
            InputSimulator::keyUpRaw(s.holdKey);
        if (s.modifiers)
            InputSimulator::modifierUp(s.modifiers);
    }
    s.down    = false;
    s.used    = false;
    s.driven  = false;
    s.driveFrames = 0;
    s.accX    = 0.0f;
    s.accY    = 0.0f;
    s.travelX = 0;
    s.travelY = 0;
}

// ------------------------------------------------------------------ 轴

void MappingEngine::processAxes(const float axis[OrbiFrame::kAxisCount], double dt,
                                bool applicationNavigation)
{
    if (!m_profile)
        return;
    if (dt <= 0.0)
        return;
    dt = std::min(dt, 0.1);   // 防止卡顿后一次性爆发

    const Profile& p = *m_profile;

    // 每帧重新判定「本帧谁在推」
    for (auto& s : m_drag) {
        s.used   = s.down;
        s.driven = false;
    }
    m_wheelMods  = ModNone;
    m_hWheelMods = ModNone;

    if (!m_enabled && !applicationNavigation)
        return;

    for (int index = 0; index < OrbiFrame::kAxisCount; ++index) {
        const AxisMap& map = p.axis[index];
        if (map.kind == AxisOutput::None || map.kind == AxisOutput::Passthrough)
            continue;

        const float value = axis[index] * map.gain;

        switch (map.kind) {
            case AxisOutput::MouseX:
                m_accMouseX += value * m_mouseSpeed * float(dt);
                break;
            case AxisOutput::MouseY:
                m_accMouseY += value * m_mouseSpeed * float(dt);
                break;
            case AxisOutput::Wheel:
                m_accWheel += value * m_wheelSteps * float(dt);
                m_wheelMods |= map.modifiers;
                break;
            case AxisOutput::HWheel:
                m_accHWheel += value * m_wheelSteps * float(dt);
                m_hWheelMods |= map.modifiers;
                break;

            case AxisOutput::Drag: {
                // 被动模式：只有用户自己按着那个键时才动作，我们不代按
                if (map.holdButton != 0xFF
                    && !InputSimulator::isButtonDown(MouseBtn(map.holdButton)))
                    break;

                DragSession* session = sessionFor(map);
                if (!session)
                    break;

                // A physical mouse button already gates passive motion.
                // Only synthetic button presses need the extra deadzone.
                const float threshold = session->down ? kDragKeepThreshold : kDragStartThreshold;
                if (!session->passive && std::fabs(value) < threshold)
                    break;

                if (session->passive && !session->down) {
                    beginDrag(*session);
                    if (!session->down)
                        break;
                }

                session->driven = true;
                const float move = value * m_dragSpeed * float(dt);
                if (map.vertical)
                    session->accY += move;
                else
                    session->accX += move;
                break;
            }

            case AxisOutput::KeyHold: {
                HoldState& state = m_hold[index];
                const KeyStroke wanted =
                    (value < 0.0f && map.keyNeg.scancode) ? map.keyNeg : map.keyPos;
                if (!state.down) {
                    if (wanted.scancode && std::fabs(value) >= map.pressThreshold) {
                        InputSimulator::keyDown(wanted);
                        state.down    = true;
                        state.sign    = (value < 0.0f) ? -1 : 1;
                        state.pressed = wanted;
                    }
                } else if (std::fabs(value) <= map.releaseThreshold) {
                    InputSimulator::keyUp(state.pressed);
                    state.down = false;
                    state.sign = 0;
                } else if (wanted.scancode
                           && ((value < 0.0f && state.sign > 0) || (value > 0.0f && state.sign < 0))
                           && std::fabs(value) >= map.pressThreshold) {
                    // 中途翻向：先松开再按另一边
                    InputSimulator::keyUp(state.pressed);
                    InputSimulator::keyDown(wanted);
                    state.sign    = (value < 0.0f) ? -1 : 1;
                    state.pressed = wanted;
                }
                break;
            }

            case AxisOutput::KeyBurst: {
                const float magnitude = std::fabs(value);
                if (magnitude < kDriveThreshold) {
                    m_burstAcc[index] = 0.0f;
                    break;
                }
                m_burstAcc[index] += magnitude * m_keyRate * float(dt);
                while (m_burstAcc[index] >= 1.0f) {
                    m_burstAcc[index] -= 1.0f;
                    const KeyStroke key = (value < 0.0f && map.keyNeg.scancode) ? map.keyNeg
                                                                              : map.keyPos;
                    if (key.scancode)
                        InputSimulator::tap(key);
                }
                break;
            }

            default:
                break;
        }
    }

    // ---- 鼠标位移 ----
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

    // ---- 滚轮（带修饰键）----
    if (std::fabs(m_accWheel) >= 1.0f) {
        const int steps = int(m_accWheel);
        m_accWheel -= float(steps);
        if (m_wheelMods)
            InputSimulator::modifierDown(m_wheelMods);
        InputSimulator::wheel(steps * 120);
        if (m_wheelMods)
            InputSimulator::modifierUp(m_wheelMods);
    }
    if (std::fabs(m_accHWheel) >= 1.0f) {
        const int steps = int(m_accHWheel);
        m_accHWheel -= float(steps);
        if (m_hWheelMods)
            InputSimulator::modifierDown(m_hWheelMods);
        InputSimulator::hWheel(steps * 120);
        if (m_hWheelMods)
            InputSimulator::modifierUp(m_hWheelMods);
    }

    // ---- 拖拽会话 ----
    for (auto& s : m_drag) {
        if (s.passive && s.down && !InputSimulator::isButtonDown(MouseBtn(s.holdButton))) {
            endDrag(s);
            continue;
        }
        if (!s.down) {
            if (s.driven)
                ++s.driveFrames;
            else
                s.driveFrames = 0;

            // 必须连续几帧都在推，才按下鼠标键；否则噪声会变成一次误点击
            if (s.driveFrames < kDragStartFrames) {
                s.used = false;
                s.accX = s.accY = 0.0f;
                continue;
            }
            beginDrag(s);
        } else if (!s.driven) {
            s.driveFrames = 0;
        }

        int stepX = int(s.accX);
        int stepY = int(s.accY);
        s.accX -= float(stepX);
        s.accY -= float(stepY);

        if (stepX || stepY) {
            InputSimulator::moveMouse(stepX, stepY);
            s.travelX += stepX;
            s.travelY += stepY;
        }

        if (std::abs(s.travelX) > m_recycleRadius || std::abs(s.travelY) > m_recycleRadius)
            recycleDrag(s);

        if (!s.driven && std::fabs(s.accX) < 1.0f && std::fabs(s.accY) < 1.0f)
            endDrag(s);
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

    for (int index = 0; index < 8; ++index) {
        if (!(changed & (1u << index)))
            continue;
        const bool pressed = (bits & (1u << index)) != 0;
        if (!pressed)
            continue;   // 目前只响应按下；长按/抬起以后再加

        const Action& a = m_profile->buttons[index];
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

}  // namespace orbi::core
