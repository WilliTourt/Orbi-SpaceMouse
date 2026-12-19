#include "OrbiSwAtl.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>

const CLSID CLSID_OrbiSwAddin =
    { 0x7E4F2A91, 0x3B5C, 0x4D8E, { 0x9A, 0x1F, 0x6C, 0x2D, 0x8B, 0x0E, 0x5F, 0x37 } };

const IID IID_ISwAddin = __uuidof(ISwAddin);
extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace {

const HINSTANCE kModule = reinterpret_cast<HINSTANCE>(&__ImageBase);
constexpr wchar_t kTimerWindowClass[] = L"OrbiSolidWorksTimerWindow";
constexpr UINT_PTR kTimerId = 1;

// Automation IDs from sldworks.tlb.
constexpr DISPID kActiveDoc = 0x01;
constexpr DISPID kActiveView = 0x10002;
constexpr DISPID kZoomByFactor = 0x18;
constexpr DISPID kTranslateBy = 0x19;
constexpr DISPID kRotateAboutCenter = 0x1A;
constexpr DISPID kRollBy = 0x46;
constexpr UINT kUpdateIntervalMs = 8;
// 单步上限：SW 的 UI 线程偶尔会被渲染卡住，恢复后如果按真实间隔补一帧大步，
// 画面上就是"跳一下"。宁可少走一点，也别让步子忽大忽小。
constexpr double kMaxStepSeconds = 0.030;
constexpr auto kInputTimeout = std::chrono::milliseconds(50);
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<double, std::milli>;
constexpr double kRotationPerSecond = 2.0;
constexpr double kPanMetersPerSecond = 0.18;
constexpr double kZoomPerSecond = 1.05;
constexpr double kAxisThreshold = 0.005;

// 实机标定（2026-12-11，SolidWorks 2026 + 这台样机）：
// X 与 Rx 的方向和 SW 的视角约定相反。
constexpr double kAxisSignX  = -1.0;
constexpr double kAxisSignRx = -1.0;

void atlLog(const char* fmt, ...)
{
    wchar_t temp[MAX_PATH] = {};
    const DWORD length = GetTempPathW(MAX_PATH, temp);
    if (!length || length + _countof(L"OrbiSwAtl.log") > MAX_PATH)
        return;

    wcscat_s(temp, L"OrbiSwAtl.log");
    FILE* file = nullptr;
    if (_wfopen_s(&file, temp, L"a") != 0)
        return;

    va_list args;
    va_start(args, fmt);
    vfprintf(file, fmt, args);
    va_end(args);
    fputc('\n', file);
    fclose(file);
}

HRESULT dispatch(IDispatch* object, DISPID id, WORD flags,
                 VARIANT* result, VARIANT* args = nullptr, UINT count = 0)
{
    DISPPARAMS params{};
    params.rgvarg = args;
    params.cArgs = count;
    return object->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags, &params,
                          result, nullptr, nullptr);
}

HRESULT getObject(IDispatch* object, DISPID id, CComPtr<IDispatch>& value)
{
    CComVariant result;
    const HRESULT hr = dispatch(object, id, DISPATCH_PROPERTYGET, &result);
    if (FAILED(hr))
        return hr;
    if (result.vt != VT_DISPATCH)
        return result.vt == VT_EMPTY || result.vt == VT_NULL ? S_FALSE : DISP_E_TYPEMISMATCH;

    value = result.pdispVal;
    return value ? S_OK : S_FALSE;
}

HRESULT moveView(IDispatch* view, DISPID method, double first)
{
    CComVariant arg(first);
    return dispatch(view, method, DISPATCH_METHOD, nullptr, &arg, 1);
}

HRESULT moveView(IDispatch* view, DISPID method, double first, double second)
{
    // IDispatch expects positional arguments in reverse order.
    CComVariant args[] = { CComVariant(second), CComVariant(first) };
    return dispatch(view, method, DISPATCH_METHOD, nullptr, args, 2);
}

DISPID findMember(IDispatch* object, const wchar_t* name)
{
    DISPID id = DISPID_UNKNOWN;
    auto* member = const_cast<wchar_t*>(name);
    if (FAILED(object->GetIDsOfNames(IID_NULL, &member, 1, LOCALE_USER_DEFAULT, &id)))
        return DISPID_UNKNOWN;
    return id;
}

HRESULT setGraphicsUpdate(IDispatch* view, DISPID property, bool enabled)
{
    CComVariant value;
    value.vt = VT_BOOL;
    value.boolVal = enabled ? VARIANT_TRUE : VARIANT_FALSE;
    DISPID named = DISPID_PROPERTYPUT;
    DISPPARAMS params{&value, &named, 1, 1};
    return view->Invoke(property, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYPUT,
                        &params, nullptr, nullptr, nullptr);
}

}  // namespace

COrbiSwAddin::~COrbiSwAddin()
{
    disconnect();
}

STDMETHODIMP COrbiSwAddin::ConnectToSW(IDispatch* app, long cookie, VARIANT_BOOL* connected)
{
    if (!connected)
        return E_POINTER;
    *connected = VARIANT_FALSE;
    if (!app)
        return E_INVALIDARG;

    if (!m_timerWindow) {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = &COrbiSwAddin::windowProc;
        windowClass.hInstance = kModule;
        windowClass.lpszClassName = kTimerWindowClass;
        m_windowClass = RegisterClassW(&windowClass);
        if (!m_windowClass)
            return HRESULT_FROM_WIN32(GetLastError());

        m_timerWindow = CreateWindowExW(0, MAKEINTATOM(m_windowClass), nullptr, 0,
                                        0, 0, 0, 0, HWND_MESSAGE, nullptr, kModule, this);
        if (!m_timerWindow || !SetTimer(m_timerWindow, kTimerId, kUpdateIntervalMs, nullptr)) {
            const DWORD error = GetLastError();
            disconnect();
            return HRESULT_FROM_WIN32(error ? error : ERROR_GEN_FAILURE);
        }

        m_app = app;
        {
        static std::atomic<int> s_instances{ 0 };
        const int index = ++s_instances;
        atlLog("[atl] instance #%d pid=%lu", index, GetCurrentProcessId());
    }
    atlLog("[atl] ConnectToSW cookie=%ld, UI timer started", cookie);
    }

    *connected = VARIANT_TRUE;
    return S_OK;
}

STDMETHODIMP COrbiSwAddin::DisconnectFromSW(VARIANT_BOOL* disconnected)
{
    disconnect();
    if (disconnected)
        *disconnected = VARIANT_TRUE;

    atlLog("[atl] DisconnectFromSW");
    return S_OK;
}

void COrbiSwAddin::disconnect()
{
    if (m_timerWindow) {
        KillTimer(m_timerWindow, kTimerId);
        DestroyWindow(m_timerWindow);
        m_timerWindow = nullptr;
    }
    if (m_windowClass) {
        UnregisterClassW(MAKEINTATOM(m_windowClass), kModule);
        m_windowClass = 0;
    }
    m_app.Release();
    m_cachedView.Release();
    m_cachedDoc.Release();
    m_graphicsUpdate = DISPID_UNKNOWN;
    m_graphicsRedraw = DISPID_UNKNOWN;
    m_lastDocCheck = 0;
    m_shared.close();
    m_lastSeq = 0;
    m_lastUpdate = {};
    m_smoothedDt = 0.0;
    m_lastInput = {};
    m_lastMotion = {};
    m_statsStart = {};
    m_motionFrames = 0;
    m_maxFrameGapMs = 0;
    m_maxApiTimeMs = 0;
    m_nextOpenAttempt = 0;
    m_motionLogged = false;
    m_nextErrorLog = 0;
}

LRESULT CALLBACK COrbiSwAddin::windowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    } else if (message == WM_TIMER && wparam == kTimerId) {
        auto* addin = reinterpret_cast<COrbiSwAddin*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (addin) {
            const CComPtr<ISwAddin> keepAlive(static_cast<ISwAddin*>(addin));
            addin->updateView();
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void COrbiSwAddin::updateView()
{
    if (!m_app || m_updating)
        return;

    const HWND foreground = GetForegroundWindow();
    if (GetWindowThreadProcessId(foreground, nullptr) != GetCurrentThreadId()
        || !IsWindowEnabled(GetAncestor(foreground, GA_ROOTOWNER)))
        return;

    const ULONGLONG now = GetTickCount64();
    if (!m_shared.isOpen()) {
        if (now < m_nextOpenAttempt)
            return;
        m_nextOpenAttempt = now + 1000;
        if (!m_shared.open())
            return;
        atlLog("[atl] shared memory connected");
    }

    const auto frameTime = Clock::now();
    const auto elapsed = frameTime - m_lastUpdate;
    if (elapsed < std::chrono::milliseconds(kUpdateIntervalMs))
        return;
    // 固定步长：用平滑后的实际节拍当 dt。
    // 直接用真实间隔会在"SW 忙一下"之后变成一大步，画面上就是忽大忽小（A→B→A+1 那种跳）。
    const double measured = m_lastUpdate == Clock::time_point{} ? kUpdateIntervalMs / 1000.0
        : std::min(std::chrono::duration<double>(elapsed).count(), kMaxStepSeconds);
    m_smoothedDt = (m_smoothedDt > 0.0) ? (m_smoothedDt * 0.85 + measured * 0.15) : measured;
    const double dt = std::clamp(m_smoothedDt, 0.008, kMaxStepSeconds);
    m_lastUpdate = frameTime;

    orbi::core::OrbiSharedState state;
    if (!m_shared.read(state))
        return;
    if (state.seq != m_lastSeq) {
        m_lastSeq = state.seq;
        m_lastInput = frameTime;
    }
    // Input and view updates run on independent clocks. Reuse a recent
    // sample between publications to avoid alternating skipped and large steps.
    if (frameTime - m_lastInput > kInputTimeout || !(state.flags & orbi::core::FlagConnected))
        return;

    double axes[orbi::core::OrbiSharedState::kMaxAxes];
    for (int i = 0; i < orbi::core::OrbiSharedState::kMaxAxes; ++i) {
        const double input = state.axis[i];
        if (!std::isfinite(input))
            return;
        axes[i] = std::abs(input) >= kAxisThreshold ? input : 0.0;
    }
    const auto [x, y, z, rx, ry, rz] = axes;
    if (!(x || y || z || rx || ry || rz))
        return;

    m_callsThisTick = ((rx || ry) ? 1 : 0) + (rz ? 1 : 0) + ((x || y) ? 1 : 0) + (z ? 1 : 0);
    m_updating = true;
    const CComPtr<IDispatch> app = m_app;
    CComPtr<IDispatch> doc;
    CComPtr<IDispatch> view;

    // 同一文档也能切换活动视图。
    if (m_cachedView && (now - m_lastDocCheck) > 500) {
        m_lastDocCheck = now;
        CComPtr<IDispatch> current;
        CComPtr<IDispatch> currentView;
        if (getObject(app, kActiveDoc, current) != S_OK ||
            getObject(current, kActiveView, currentView) != S_OK ||
            currentView.p != m_cachedView.p) {
            m_cachedDoc.Release();
            m_cachedView.Release();
        }
    }

    const wchar_t* step = L"ActiveDoc";
    HRESULT hr = S_OK;
    if (m_cachedView) {
        doc  = m_cachedDoc;
        view = m_cachedView;
    } else {
        hr = getObject(app, kActiveDoc, doc);
        if (hr == S_OK) {
            step = L"ActiveView";
            hr = getObject(doc, kActiveView, view);
        }
        if (hr == S_OK) {
            m_cachedDoc  = doc;
            m_cachedView = view;
            m_lastDocCheck = now;
            m_graphicsUpdate = findMember(view, L"EnableGraphicsUpdate");
            m_graphicsRedraw = findMember(doc, L"GraphicsRedraw2");
        }
    }

    // Apply all increments to the same view before it presents an intermediate pose.
    bool redrawAfterMotion = false;
    if (hr == S_OK && m_callsThisTick > 1 && m_graphicsUpdate != DISPID_UNKNOWN &&
        m_graphicsRedraw != DISPID_UNKNOWN) {
        CComVariant enabled;
        if (SUCCEEDED(dispatch(view, m_graphicsUpdate, DISPATCH_PROPERTYGET, &enabled)) &&
            enabled.vt == VT_BOOL && enabled.boolVal == VARIANT_TRUE) {
            redrawAfterMotion = SUCCEEDED(setGraphicsUpdate(view, m_graphicsUpdate, false));
        }
    }
    if (hr == S_OK && (rx || ry)) {
        step = L"RotateAboutCenter";
        hr = moveView(view, kRotateAboutCenter, rx * kAxisSignRx * kRotationPerSecond * dt,
                      -ry * kRotationPerSecond * dt);
    }
    if (hr == S_OK && rz) {
        step = L"RollBy";
        hr = moveView(view, kRollBy, -rz * kRotationPerSecond * dt);
    }
    if (hr == S_OK && (x || y)) {
        step = L"TranslateBy";
        hr = moveView(view, kTranslateBy, x * kAxisSignX * kPanMetersPerSecond * dt,
                      -y * kPanMetersPerSecond * dt);
    }
    if (hr == S_OK && z) {
        step = L"ZoomByFactor";
        hr = moveView(view, kZoomByFactor, std::exp(-z * kZoomPerSecond * dt));
    }

    if (redrawAfterMotion) {
        HRESULT redraw = setGraphicsUpdate(view, m_graphicsUpdate, true);
        if (SUCCEEDED(redraw))
            redraw = dispatch(doc, m_graphicsRedraw, DISPATCH_METHOD, nullptr);
        if (hr == S_OK && FAILED(redraw)) {
            step = L"RestoreGraphicsUpdate";
            hr = redraw;
        }
    }

    if (FAILED(hr)) {
        // 文档关掉/切换时视图指针会失效，下帧重新取
        m_cachedDoc.Release();
        m_cachedView.Release();
    }

    if (FAILED(hr) && now >= m_nextErrorLog) {
        m_nextErrorLog = now + 2000;
        atlLog("[atl] %ls hr=0x%08X", step, unsigned(hr));
    } else if (hr == S_OK) {
        if (!m_motionLogged) {
            m_motionLogged = true;
            atlLog("[atl] applied first motion frame seq=%u", state.seq);
        }

        const double frameGapMs = Milliseconds(elapsed).count();
        if (frameTime - m_lastMotion > elapsed + std::chrono::milliseconds(1)) {
            m_statsStart = frameTime;
            m_motionFrames = 0;
            m_maxFrameGapMs = 0;
            m_maxApiTimeMs = 0;
        }
        m_lastMotion = frameTime;
        ++m_motionFrames;
        m_maxFrameGapMs = std::max(m_maxFrameGapMs, frameGapMs);
        m_maxApiTimeMs = std::max(m_maxApiTimeMs, Milliseconds(Clock::now() - frameTime).count());
        const double windowMs = Milliseconds(frameTime - m_statsStart).count();
        if (windowMs >= 2000) {
            atlLog("[atl] motion %.1f Hz, max frame gap %.1f ms, max API time %.1f ms",
                   (m_motionFrames - 1) * 1000.0 / windowMs, m_maxFrameGapMs, m_maxApiTimeMs);
            m_statsStart = frameTime;
            m_motionFrames = 1;
            m_maxFrameGapMs = 0;
            m_maxApiTimeMs = 0;
        }
    }
    if ((++m_traceTick % 20) == 0) {
        atlLog("[atl] tick dt=%.1fms api=%.1fms calls=%d axes=%.2f %.2f %.2f %.2f %.2f %.2f",
               dt * 1000.0, Milliseconds(Clock::now() - frameTime).count(), m_callsThisTick,
               axes[0], axes[1], axes[2], axes[3], axes[4], axes[5]);
    }

    m_updating = false;
}
