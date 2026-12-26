// OrbiNavLib.cpp — an Orbi-backed implementation of the 3Dconnexion Navigation Library
// (TDxNavLib.dll). Fusion loads this DLL natively and passes property accessors; we read
// six axes from OrbiStudio's shared memory and drive the camera through those accessors
// at display rate on the thread that created the session.
//
// Camera math is adapted from Axial (MIT, Copyright (c) 2026 Olaf Marzocchi), see
// LICENSE-axial-MIT.txt and axial/navigation.hpp.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <navlib/navlib.h>
#include "axial/navigation.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <limits>
#include <memory>
#include <mutex>
#include <string>

#pragma comment(lib, "winmm.lib")

using namespace navlib;

// ---------------------------------------------------------------------------- log

static void navLog(const char* fmt, ...)
{
    char dir[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableA("APPDATA", dir, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return;
    std::string folder = std::string(dir) + "\\Orbi";
    CreateDirectoryA(folder.c_str(), nullptr);
    std::string path = folder + "\\fusion-navlib.log";

    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "a") != 0 || !f)
        return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f, "%02d:%02d:%02d.%03d ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

// ---------------------------------------------------------------------------- shared memory

#pragma pack(push, 8)
struct OrbiSharedState
{
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    uint32_t flags;
    float axis[6];
    uint32_t buttons;
    float period;
    uint32_t rateHz;
    char deviceName[64];
};
#pragma pack(pop)
static_assert(sizeof(OrbiSharedState) == 116, "shared memory layout changed");

static constexpr uint32_t kOrbiMagic = 0x4F524249u;
static constexpr uint32_t kOrbiConnected = 1u;

// Per-axis direction / global gain. Editable at runtime via %APPDATA%\Orbi\navlib.ini
// (re-read every 0.5 s). Default all inverted because the Orbi axes are opposite to
// what the navlib camera math expects.
static std::array<double, 6> g_sign = { 1.0, 1.0, -1.0, -1.0, -1.0, 1.0 };
// Orbi shared-memory axis index feeding each navlib axis. Orbi's Y/Z and Ry/Rz are
// swapped relative to the SpaceMouse/navlib order, confirmed on real hardware.
static constexpr int g_source[6] = { 0, 2, 1, 3, 5, 4 };
static double g_gain = 1.0;
static uint64_t g_lastConfigRead = 0;
static bool g_loggedConfig = false;

static void reloadConfig(uint64_t now)
{
    if (now - g_lastConfigRead < 500000000ull)
        return;
    g_lastConfigRead = now;

    char dir[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableA("APPDATA", dir, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return;
    std::string path = std::string(dir) + "\\Orbi\\navlib.ini";

    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "r") != 0 || !f)
        return;
    char line[160];
    while (fgets(line, sizeof(line), f)) {
        char* p = line;
        while (*p == ' ' || *p == '\t')
            ++p;
        if (std::strncmp(p, "sign", 4) == 0 && p[4] >= '0' && p[4] <= '5' && p[5] == '=') {
            g_sign[p[4] - '0'] = std::atof(p + 6);
        } else if (std::strncmp(p, "gain=", 5) == 0) {
            g_gain = std::atof(p + 5);
        }
    }
    fclose(f);

    if (!g_loggedConfig) {
        g_loggedConfig = true;
        navLog("config loaded: sign=%.0f,%.0f,%.0f,%.0f,%.0f,%.0f gain=%.3f",
               g_sign[0], g_sign[1], g_sign[2], g_sign[3], g_sign[4], g_sign[5], g_gain);
    }
}

static uint64_t nowNs()
{
    static const uint64_t freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return uint64_t(f.QuadPart);
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    const uint64_t v = uint64_t(c.QuadPart);
    return v / freq * 1000000000ull + (v % freq) * 1000000000ull / freq;
}

// ---------------------------------------------------------------------------- session types

struct Slot
{
    std::string name;
    fnGetProperty_t get = nullptr;
    fnSetProperty_t set = nullptr;
    param_t param = 0;
    value_t cached;
    bool hasValue = false;
    std::string text;
};

static long failure(unsigned code)
{
    return make_result_code(code);
}

struct Session;
static std::mutex g_mutex;
static std::map<nlHandle_t, std::shared_ptr<Session>> g_sessions;
static std::atomic<nlHandle_t> g_active{ 0 };
static nlHandle_t g_nextHandle = 1;

static std::shared_ptr<Session> findSession(nlHandle_t h)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_sessions.find(h);
    return it == g_sessions.end() ? nullptr : it->second;
}

struct Session : std::enable_shared_from_this<Session>
{
    nlHandle_t handle = 0;
    std::string app;
    std::map<std::string, Slot, std::less<>> properties;

    bool active = true;
    bool focused = true;
    bool moving = false;
    bool rowMajor = false;
    bool closed = false;

    HWND hwnd = nullptr;
    UINT_PTR timerId = 0;
    DWORD threadId = 0;

    std::array<int16_t, 6> axes{};
    uint64_t lastFrame = 0;
    uint64_t lastInput = 0;

    HANDLE map = nullptr;
    const OrbiSharedState* shared = nullptr;
    uint64_t lastOpenTry = 0;
    std::atomic<uint32_t> lastSeq{ 0 };

    // statistics
    uint64_t tickCount = 0;
    uint64_t appliedCount = 0;
    uint64_t lastStats = 0;
    uint64_t inputFrames = 0;
    uint64_t lastInputFrames = 0;
    bool loggedFirstFrame = false;
    std::map<std::string, bool> loggedReads;
    std::map<std::string, bool> loggedWrites;

    Slot* slot(const char* name)
    {
        auto it = properties.find(name);
        return it == properties.end() ? nullptr : &it->second;
    }

    bool get(const char* name, value_t& value)
    {
        if (closed)
            return false;
        Slot* s = slot(name);
        if (!s)
            return false;
        if (s->get) {
            if (s->get(s->param, s->name.c_str(), &value) == 0)
                return true;
            if (closed)
                return false;
        }
        if (s->hasValue) {
            value = s->cached;
            return true;
        }
        return false;
    }

    bool set(const char* name, const value_t& value)
    {
        if (closed)
            return false;
        Slot* s = slot(name);
        if (!s || !s->set)
            return false;
        return s->set(s->param, s->name.c_str(), &value) == 0;
    }

    void openShared()
    {
        uint64_t now = nowNs();
        if (shared || now - lastOpenTry < 500000000ull)
            return;
        lastOpenTry = now;

        // Same kernel object name OrbiStudio uses: Local\\OrbiRuntime (two backslashes).
        struct Candidate { const wchar_t* name; };
        const wchar_t* candidates[] = { L"Local\\\\OrbiRuntime", L"Local\\OrbiRuntime" };
        for (const wchar_t* name : candidates) {
            HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
            if (!m)
                continue;
            void* view = MapViewOfFile(m, FILE_MAP_READ, 0, 0, sizeof(OrbiSharedState));
            if (!view) {
                CloseHandle(m);
                continue;
            }
            map = m;
            shared = reinterpret_cast<const OrbiSharedState*>(view);
            navLog("shared memory opened (%ls, view=%p magic=0x%08X flags=0x%X seq=%u)",
                   name, view, shared->magic, shared->flags, shared->seq);
            return;
        }
        navLog("shared memory not available yet (err=%lu)", GetLastError());
    }

    void stopMotion()
    {
        axes.fill(0);
        if (moving) {
            moving = false;
            set("motion", value_t(false));
        }
        lastFrame = 0;
    }

    void pollInput()
    {
        if (!shared) {
            openShared();
            if (!shared)
                return;
        }
        const OrbiSharedState* s = shared;
        if (s->magic != kOrbiMagic) {
            if (moving)
                stopMotion();
            return;
        }
        const bool connected = (s->flags & kOrbiConnected) != 0;
        reloadConfig(nowNs());
        std::array<int16_t, 6> a{};
        if (connected) {
            for (int i = 0; i < 6; ++i) {
                const double v = double(s->axis[g_source[i]]) * g_sign[i] * g_gain;
                if (!std::isfinite(v))
                    continue;
                // Studio can publish extended output above 100%. Preserve it here.
                constexpr double maxAxis = std::numeric_limits<int16_t>::max();
                a[i] = int16_t(std::lround(std::clamp(v * 350.0, -maxAxis, maxAxis)));
            }
        }
        bool nonzero = false;
        for (int i = 0; i < 6; ++i)
            if (a[i] != 0)
                nonzero = true;

        const uint64_t t = nowNs();
        if (nonzero) {
            axes = a;
            ++inputFrames;
            if (!moving) {
                moving = true;
                lastFrame = 0;
                set("motion", value_t(true));
                if (!loggedFirstFrame)
                    navLog("motion started axes=%d,%d,%d,%d,%d,%d", a[0], a[1], a[2], a[3], a[4], a[5]);
            }
            lastInput = t;
        } else {
            if (moving)
                stopMotion();
            else
                axes.fill(0);
        }
    }

    void frame()
    {
        if (closed || !active || !focused)
            return;
        ++tickCount;
        if (g_active.load(std::memory_order_relaxed) != handle) {
            if (moving)
                stopMotion();
            return;
        }

        pollInput();

        const uint64_t t = nowNs();
        if (moving && lastInput && t - lastInput > 250000000ull)
            stopMotion();

        if (!closed && moving) {
            const double dt = lastFrame ? double(t - lastFrame) / 1e9 : 1.0 / 120.0;
            lastFrame = t;

            value_t affine;
            if (get("view.affine", affine) && affine.type == matrix_type && !closed) {
                double m[16];
                auto idx = [&](int i) { return rowMajor ? (i % 4) * 4 + i / 4 : i; };
                for (int i = 0; i < 16; ++i)
                    m[i] = affine.matrix[idx(i)];
                bool finiteAll = true;
                for (double x : m)
                    if (!std::isfinite(x))
                        finiteAll = false;
                if (finiteAll) {
                    sn::Camera c{ { m[0], m[1], m[2] }, { m[4], m[5], m[6] }, { m[8], m[9], m[10] },
                                  { m[12], m[13], m[14] } };
                    bool perspective = true;
                    bool rotatable = true;
                    value_t v;
                    if (get("view.perspective", v) && v.type == bool_type)
                        perspective = v.b;
                    if (get("view.rotatable", v) && v.type == bool_type)
                        rotatable = v.b;
                    if (closed)
                        return;
                    if (get("view.constructionPlane", v) && v.type == plane_type && !perspective) {
                        sn::Vec normal{ v.plane.n.x, v.plane.n.y, v.plane.n.z };
                        double n = sn::length(normal);
                        if (n > 1e-12 && std::abs(sn::dot(c.back, normal) / n) > 0.9999)
                            rotatable = false;
                    }

                    sn::Vec pivot{};
                    bool supplied = false;
                    if (get("pivot.position", v) && v.type == point_type) {
                        pivot = { v.point.x, v.point.y, v.point.z };
                        supplied = true;
                    }
                    if (!supplied && get("view.target", v) && v.type == point_type) {
                        pivot = { v.point.x, v.point.y, v.point.z };
                        supplied = true;
                    }
                    if (!supplied && get("model.extents", v) && v.type == box_type)
                        pivot = { (v.box.min.x + v.box.max.x) / 2, (v.box.min.y + v.box.max.y) / 2,
                                  (v.box.min.z + v.box.max.z) / 2 };
                    if (!std::isfinite(pivot.x) || !std::isfinite(pivot.y) || !std::isfinite(pivot.z))
                        return;

                    double scale = std::max(1e-3, sn::length(c.position - pivot));
                    if (get("view.focusDistance", v) && v.type == double_type && std::isfinite(v.d) && v.d > 0)
                        scale = v.d;

                    value_t extents;
                    bool hasExtents = !perspective && get("view.extents", extents) && extents.type == box_type;
                    if (hasExtents)
                        scale = std::max(1e-3, extents.box.max.y - extents.box.min.y);
                    if (closed || !std::isfinite(scale))
                        return;

                    sn::NavigationView view{ c, pivot, perspective, rotatable, true, hasExtents };
                    if (hasExtents)
                        view.extents = { extents.box.min.x, extents.box.min.y, extents.box.min.z,
                                         extents.box.max.x, extents.box.max.y, extents.box.max.z };
                    view.advance(axes, dt, scale);
                    c = view.camera;

                    const double next[16] = {
                        c.right.x, c.right.y, c.right.z, 0,
                        c.up.x, c.up.y, c.up.z, 0,
                        c.back.x, c.back.y, c.back.z, 0,
                        c.position.x, c.position.y, c.position.z, 1
                    };
                    bool ok = true;
                    for (double x : next)
                        if (!std::isfinite(x))
                            ok = false;
                    if (ok) {
                        for (int i = 0; i < 16; ++i)
                            affine.matrix[idx(i)] = next[i];
                        set("transaction", value_t(long(1)));
                        const bool wrote = set("view.affine", affine);
                        if (hasExtents && axes[1]) {
                            extents.box.min.x = view.extents[0];
                            extents.box.min.y = view.extents[1];
                            extents.box.max.x = view.extents[3];
                            extents.box.max.y = view.extents[4];
                            set("view.extents", extents);
                        }
                        set("transaction", value_t(long(0)));
                        if (wrote) {
                            ++appliedCount;
                            if (!loggedFirstFrame && appliedCount >= 1) {
                                loggedFirstFrame = true;
                                navLog("first camera update applied (axes=%d,%d,%d,%d,%d,%d dt=%.4f scale=%.4f perspective=%d)",
                                       axes[0], axes[1], axes[2], axes[3], axes[4], axes[5], dt, scale, int(perspective));
                            }
                        } else if (appliedCount == 0) {
                            static bool loggedSetFail = false;
                            if (!loggedSetFail) {
                                loggedSetFail = true;
                                navLog("set(view.affine) failed (slot get=%d set=%d)",
                                       slot("view.affine") && slot("view.affine")->get,
                                       slot("view.affine") && slot("view.affine")->set);
                            }
                        }
                    }
                }
            }
        }

        if (t - lastStats >= 1000000000ull) {
            navLog("stats ticks=%llu/s cam=%llu/s inputs=%llu/s axes=%d,%d,%d,%d,%d,%d moving=%d active=%d focused=%d",
                   (unsigned long long)tickCount, (unsigned long long)appliedCount,
                   (unsigned long long)(inputFrames - lastInputFrames),
                   axes[0], axes[1], axes[2], axes[3], axes[4], axes[5],
                   int(moving), int(active), int(focused));
            tickCount = 0;
            appliedCount = 0;
            lastInputFrames = inputFrames;
            lastStats = t;
        }
    }
};

// ---------------------------------------------------------------------------- window + timer

static const wchar_t* kClassName = L"OrbiNavLibTimerWindow";

static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_TIMER) {
        auto* s = reinterpret_cast<Session*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (s) {
            __try {
                s->frame();
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                navLog("EXCEPTION in frame() code=0x%08X", GetExceptionCode());
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static bool ensureWindowClass()
{
    static std::once_flag once;
    static bool ok = false;
    std::call_once(once, [] {
        HMODULE m = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&wndProc), &m);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = m;
        wc.lpszClassName = kClassName;
        ok = RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    });
    return ok;
}

// ---------------------------------------------------------------------------- exports

extern "C" long __cdecl NlCreate(nlHandle_t* pnh, const char* appname, const accessor_t accessors[],
                                 size_t count, const nlCreateOptions_t* options)
{
    if (!pnh)
        return failure(navlib_errc::invalid_argument);
    *pnh = 0;
    if (!appname || (!accessors && count) || count > 256)
        return failure(navlib_errc::invalid_argument);

    try {
        auto s = std::make_shared<Session>();
        s->app = appname;
        s->rowMajor = options && (options->options & row_major_order) != 0;

        std::string names;
        for (size_t i = 0; i < count; ++i) {
            if (!accessors[i].name)
                return failure(navlib_errc::invalid_argument);
            Slot slot;
            slot.name = accessors[i].name;
            slot.get = accessors[i].fnGet;
            slot.set = accessors[i].fnSet;
            slot.param = accessors[i].param;
            if (!names.empty())
                names += ",";
            names += slot.name;
            s->properties.emplace(slot.name, std::move(slot));
        }

        {
            std::lock_guard<std::mutex> lock(g_mutex);
            s->handle = g_nextHandle++;
            g_sessions.emplace(s->handle, s);
        }

        navLog("NlCreate app='%s' handle=%llu count=%zu multi=%d rowMajor=%d thread=%lu",
               appname, (unsigned long long)s->handle, count,
               options ? int(options->bMultiThreaded) : 0, int(s->rowMajor), GetCurrentThreadId());
        navLog("  accessors: %s", names.c_str());

        if (!ensureWindowClass()) {
            navLog("RegisterClassExW failed err=%lu", GetLastError());
        }
        HMODULE mod = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&wndProc), &mod);
        HWND hwnd = CreateWindowExW(0, kClassName, L"OrbiNavLib", 0, 0, 0, 0, 0,
                                    HWND_MESSAGE, nullptr, mod, nullptr);
        if (!hwnd) {
            navLog("CreateWindowExW failed err=%lu", GetLastError());
            std::lock_guard<std::mutex> lock(g_mutex);
            g_sessions.erase(s->handle);
            return failure(navlib_errc::error);
        }
        s->hwnd = hwnd;
        s->threadId = GetCurrentThreadId();
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s.get()));

        s->openShared();
        timeBeginPeriod(1);
        s->timerId = SetTimer(hwnd, 1, 8, nullptr);
        s->lastStats = nowNs();
        g_active.store(s->handle, std::memory_order_relaxed);
        *pnh = s->handle;

        navLog("NlCreate -> OK handle=%llu hwnd=%p timer=%llu", (unsigned long long)s->handle,
               (void*)hwnd, (unsigned long long)s->timerId);
        return 0;
    } catch (...) {
        return failure(navlib_errc::not_enough_memory);
    }
}

extern "C" long __cdecl NlClose(nlHandle_t handle)
{
    auto s = findSession(handle);
    if (!s)
        return failure(navlib_errc::invalid_argument);

    navLog("NlClose handle=%llu", (unsigned long long)handle);

    if (s->hwnd) {
        if (s->timerId)
            KillTimer(s->hwnd, 1);
        s->timerId = 0;
        SetWindowLongPtrW(s->hwnd, GWLP_USERDATA, 0);
        DestroyWindow(s->hwnd);
        s->hwnd = nullptr;
    }
    s->stopMotion();
    s->closed = true;
    if (s->shared) {
        UnmapViewOfFile(s->shared);
        s->shared = nullptr;
    }
    if (s->map) {
        CloseHandle(s->map);
        s->map = nullptr;
    }

    nlHandle_t expected = handle;
    g_active.compare_exchange_strong(expected, 0);
    bool empty = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_sessions.erase(handle);
        empty = g_sessions.empty();
    }
    if (empty)
        timeEndPeriod(1);
    return 0;
}

extern "C" propertyType_t __cdecl NlGetType(property_t name)
{
    if (!name)
        return unknown_type;
    for (const auto& p : propertyDescription) {
        if (std::strcmp(p.name, name) == 0)
            return p.type;
    }
    return unknown_type;
}

extern "C" long __cdecl NlReadValue(nlHandle_t handle, property_t name, value_t* out)
{
    auto s = findSession(handle);
    if (!s || !name || !out)
        return failure(navlib_errc::invalid_argument);

    const std::string n = name;
    if (n == "active") {
        *out = value_t(s->active && g_active.load(std::memory_order_relaxed) == handle);
        return 0;
    }
    if (n == "focus") {
        *out = value_t(s->focused);
        return 0;
    }
    if (n == "motion") {
        *out = value_t(s->moving);
        return 0;
    }
    if (n == "device.present") {
        const bool present = s->shared && s->shared->magic == kOrbiMagic && (s->shared->flags & kOrbiConnected);
        *out = value_t(present);
        return 0;
    }
    if (n == "frame.timingSource") {
        *out = value_t(long(0));
        return 0;
    }

    if (!s->get(name, *out)) {
        if (!s->loggedReads[n]) {
            s->loggedReads[n] = true;
            navLog("NlReadValue: property not found '%s'", name);
        }
        return failure(navlib_errc::property_not_found);
    }
    if (!s->loggedReads[n]) {
        s->loggedReads[n] = true;
        navLog("NlReadValue '%s' ok (type=%d)", name, int(out->type));
    }
    return 0;
}

extern "C" long __cdecl NlWriteValue(nlHandle_t handle, property_t name, const value_t* value)
{
    auto s = findSession(handle);
    if (!s || !name || !value)
        return failure(navlib_errc::invalid_argument);

    const std::string n = name;
    if (n == "active") {
        const bool on = value->b != 0;
        s->active = on;
        if (on)
            g_active.store(handle, std::memory_order_relaxed);
        else {
            nlHandle_t expected = handle;
            g_active.compare_exchange_strong(expected, 0);
            s->stopMotion();
        }
        if (!s->loggedWrites[n]) { s->loggedWrites[n] = true; navLog("NlWriteValue active=%d", int(on)); }
        return 0;
    }
    if (n == "focus") {
        s->focused = value->b != 0;
        if (!s->focused)
            s->stopMotion();
        if (!s->loggedWrites[n]) { s->loggedWrites[n] = true; navLog("NlWriteValue focus=%d", int(s->focused)); }
        return 0;
    }
    if (n == "motion") {
        if (value->type == bool_type && !value->b)
            s->stopMotion();
        return 0;
    }
    if (n == "transaction" || n == "frame.time" || n == "frame.timingSource" ||
        n == "commands.tree" || n == "commands.activeCommand" || n == "images" ||
        n == "events.keyPress" || n == "events.keyRelease" || n == "view.affine" || n == "view.extents") {
        if (!s->loggedWrites[n]) { s->loggedWrites[n] = true; navLog("NlWriteValue '%s' type=%d (accepted)", name, int(value->type)); }
        return 0;
    }

    Slot* sl = s->slot(name);
    if (!sl) {
        if (!s->loggedWrites[n]) {
            s->loggedWrites[n] = true;
            navLog("NlWriteValue: property not found '%s' (type=%d)", name, int(value->type));
        }
        return failure(navlib_errc::property_not_found);
    }
    if (sl->set) {
        if (sl->set(sl->param, sl->name.c_str(), value) != 0)
            return failure(navlib_errc::invalid_argument);
    }
    if (!s->loggedWrites[n]) { s->loggedWrites[n] = true; navLog("NlWriteValue '%s' type=%d", name, int(value->type)); }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(inst);
    return TRUE;
}
