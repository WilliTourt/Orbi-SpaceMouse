// ---------------------------------------------------------------------------
//  Orbi RPC 服务端 + 控制器窗口
//
//  原厂插件发现设备的顺序（实测逆向结论）：
//    1. FindWindowW(L"MAGELLAN_3D_CONTROLLER")  —— 找不到就放弃，连 RPC 都不建
//    2. 建立 ncalrpc 绑定到 Magellan3DController 端点
//    3. 向控制器窗口 PostMessage(CommandEvent, 0x6C2F / 0x6C3A, 插件自己的 HWND)
//    4. 之后靠 MotionEvent 通知它去读轴（opnum 3 = ReadAxes，12 字节 = 6×int16）
//
//  所以这个程序必须同时提供三样东西：
//    · 那个窗口（类名 MAGELLAN_3D_CONTROLLER）
//    · RPC 端点（返回 Orbi 的六轴）
//    · 运动通知（有动作时往插件窗口投 MotionEvent）
// ---------------------------------------------------------------------------

#include "controller.h"
#include "space_mouse_window.hpp"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <thread>

// ---------------------------------------------------------------------------
//  数据源：OrbiStudio 发布在 Local\OrbiRuntime
// ---------------------------------------------------------------------------

#pragma pack(push, 8)
struct OrbiState
{
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    uint32_t flags;
    float    axis[6];
    uint32_t buttons;
    float    period;
    uint32_t rateHz;
    char     deviceName[64];
};
#pragma pack(pop)

static_assert(sizeof(OrbiState) == 116, "shared state layout drift");

namespace {

constexpr uint32_t kMagic        = 0x4F524249u;  // 'ORBI'
constexpr uint32_t kFlagConnect  = 1u << 0;
// 插件内部把轴值除以 46811.4 归一化。满量程给 32767 实测太猛（模型晃），
// 默认按 1/8 走，可以用 --gain N 调。
constexpr float    kDefaultGain  = 2048.0f;
constexpr float    kMotionEps    = 0.02f;        // 进入"运动中"的阈值
constexpr float    kIdleEps      = 0.006f;       // 退出"运动中"的阈值（迟滞，防止抖）
constexpr int      kIdleFrames   = 15;           // 连续这么多帧才算真的停了（约 240ms）

float g_gain = kDefaultGain;

OrbiState g_snapshot = {};
void*     g_view     = nullptr;
DWORD     g_lastTry  = 0;

const OrbiState* current()
{
    if (!g_view) {
        const DWORD now = GetTickCount();
        if (g_lastTry != 0 && now - g_lastTry < 500)
            return nullptr;
        g_lastTry = now;

        HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\OrbiRuntime");
        if (!m)
            return nullptr;

        g_view = MapViewOfFile(m, FILE_MAP_READ, 0, 0, sizeof(OrbiState));
        if (!g_view) {
            CloseHandle(m);
            return nullptr;
        }
    }

    const auto* s = static_cast<const OrbiState*>(g_view);
    if (s->magic != kMagic || s->version != 1)
        return nullptr;

    std::memcpy(&g_snapshot, s, sizeof(OrbiState));
    return &g_snapshot;
}

// 控制器窗口状态
space_mouse::Controller* g_ctrl    = nullptr;
HWND                     g_ctlWnd  = nullptr;
bool                     g_wasMoving = false;
bool                     g_sawClient = false;
int                      g_idleCount = 0;

// RPC 端点名（全局，方便 lambda 里用）
wchar_t g_endpoint[256] = L"Magellan3DController";

void pollDeviceAndNotify()
{
    if (!g_ctrl)
        return;

    const OrbiState* s = current();
    if (!s)
        return;

    bool moving = false;
    float peak  = 0.0f;
    for (int i = 0; i < 6; ++i) {
        const float a = std::fabs(s->axis[i]);
        if (a > peak)
            peak = a;
    }
    moving = (peak > kMotionEps) || (g_wasMoving && peak > kIdleEps);

    if (!g_ctrl->client)
        return;   // 插件还没报到，先别发

    if (moving) {
        // 每个周期都投一次：插件会合并排队的消息，最后一条非零就够
        PostMessageW(g_ctrl->client, g_ctrl->motion, 1, 0);
        g_wasMoving = true;
        g_idleCount = 0;
    } else if (g_wasMoving) {
        // 迟滞：连续若干帧都接近零才算真的回中，避免抖动时不停清零
        if (++g_idleCount > kIdleFrames) {
            PostMessageW(g_ctrl->client, g_ctrl->motion, 0, 0);
            g_wasMoving = false;
            g_idleCount = 0;
            std::puts("device idle -> sent MotionEvent(0,0)");
        }
    }
}

LRESULT CALLBACK ctlProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_TIMER && wp == 1) {
        pollDeviceAndNotify();
        return 0;
    }

    // 先把 client 报到这件事记下来，其余交给公共过程
    if (g_ctrl && msg == g_ctrl->command && (wp == 0x6c2f || wp == 0x6c3a)) {
        HWND client = reinterpret_cast<HWND>(lp);
        DWORD owner = 0;
        if (client && GetWindowThreadProcessId(client, &owner) &&
            (g_ctrl->cad_pid == 0 || owner == g_ctrl->cad_pid)) {
            g_ctrl->client = client;
            if (!g_sawClient) {
                g_sawClient = true;
                std::printf("plugin checked in: command=0x%04X client HWND=%p (pid %lu)\n",
                            static_cast<unsigned>(wp), static_cast<void*>(client),
                            static_cast<unsigned long>(owner));

                // 关键一步：告诉插件「设备在这儿，有 6 根轴、2 个键」。
                // 插件只在这条消息里写 [ctx+0x108]，不写就永远是 0，
                // 而 0x42ED5 那道闸门要求它 >= 1，否则每帧直接返回、视图不动。
                PostMessageW(client, g_ctrl->command, 0x6C39, MAKELPARAM(6, 2));
                std::puts("  -> sent CommandEvent(0x6C39, MAKELPARAM(6,2)) to unblock the view path");
            }
        }
        return 0;
    }

    return space_mouse::controller_proc(hwnd, msg, wp, lp);
}

DWORD findPidByName(const wchar_t* exe)
{
    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return 0;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exe) == 0) {
                pid = pe.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

}  // namespace

// ---------------------------------------------------------------------------
//  RPC 接口实现
// ---------------------------------------------------------------------------

static bool sampleMode;

void Op0(long* a, long* b, long* c, long* d)
{
    *a = *b = *c = *d = 0;
}

void Op1(long* a)
{
    *a = 0;
}

void Op2(long a, long b)
{
    (void)a;
    (void)b;
}

void ReadAxes(short axes[6])
{
    static const short kSample[6] = {-32768, -257, -1, 0, 256, 32767};

    if (sampleMode) {
        std::copy_n(kSample, 6, axes);
        return;
    }

    const OrbiState* s = current();
    if (!s) {
        std::fill_n(axes, 6, short{0});
        return;
    }

    for (int i = 0; i < 6; ++i) {
        float v = s->axis[i];
        if (v < -1.0f)
            v = -1.0f;
        if (v > 1.0f)
            v = 1.0f;
        axes[i] = static_cast<short>(v * g_gain);
    }

    // 自续：读完立刻告诉插件「还有新的」。
    // 这样整条链路由插件自己的处理速度驱动，不用等 16ms 的定时器，
    // 省掉一轮「数据在等通知」的延迟。插件会合并排队消息，多发不会积压。
    float peak = 0.0f;
    for (int i = 0; i < 6; ++i) {
        const float a = std::fabs(s->axis[i]);
        if (a > peak)
            peak = a;
    }
    if (g_ctrl && g_ctrl->client && peak > kMotionEps)
        PostMessageW(g_ctrl->client, g_ctrl->motion, 1, 0);

    static int tick = 0;
    if ((tick++ % 40) == 0) {
        std::printf("ReadAxes %6d %6d %6d %6d %6d %6d   (conn=%d seq=%u)\n", axes[0], axes[1],
                    axes[2], axes[3], axes[4], axes[5], (s->flags & kFlagConnect) ? 1 : 0, s->seq);
    }
}

void Op4(long a, long b, long c, long* d)
{
    (void)a;
    (void)b;
    (void)c;
    *d = 0;
}

// ---------------------------------------------------------------------------

int wmain(int argc, wchar_t** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    DWORD swPid     = 0;

    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"--sample") == 0)
            sampleMode = true;
        else if (std::wcscmp(argv[i], L"--sw-pid") == 0 && i + 1 < argc)
            swPid = static_cast<DWORD>(_wtoi(argv[++i]));
        else if (std::wcscmp(argv[i], L"--gain") == 0 && i + 1 < argc)
            g_gain = static_cast<float>(_wtof(argv[++i]));
        else
            wcscpy_s(g_endpoint, argv[i]);
    }

    if (swPid == 0)
        swPid = findPidByName(L"SLDWORKS.exe");
    if (swPid == 0)
        std::puts("SolidWorks not running yet; the controller window will accept the first plugin that checks in");
    std::printf("target SolidWorks pid = %lu\n", static_cast<unsigned long>(swPid));

    // ---- RPC 服务放到后台线程，主线程留给窗口消息 ----
    std::thread rpc([] {
        RPC_STATUS s = RpcServerUseProtseqEpW(reinterpret_cast<RPC_WSTR>(const_cast<wchar_t*>(L"ncalrpc")),
                                              RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                                              reinterpret_cast<RPC_WSTR>(g_endpoint), nullptr);
        if (s == RPC_S_OK)
            s = RpcServerRegisterIfEx(Controller_v1_0_s_ifspec, nullptr, nullptr,
                                      RPC_IF_ALLOW_LOCAL_ONLY, RPC_C_LISTEN_MAX_CALLS_DEFAULT,
                                      nullptr);
        if (s == RPC_S_OK) {
            std::printf("RPC listening on %ls\n", g_endpoint);
            s = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, FALSE);
        }
        if (s)
            std::fprintf(stderr, "RPC server status %lu\n", s);
    });

    // ---- 控制器窗口 ----
    space_mouse::Controller state{};
    state.cad_pid = swPid;
    g_ctrl        = &state;

    WNDCLASSW wc{};
    wc.lpfnWndProc   = ctlProc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"MAGELLAN_3D_CONTROLLER";
    if (!RegisterClassW(&wc)) {
        const DWORD e = GetLastError();
        if (e != ERROR_CLASS_ALREADY_EXISTS) {
            std::fprintf(stderr, "RegisterClass failed: %lu\n", e);
            return 3;
        }
    }

    HWND hwnd = CreateWindowExW(0, L"MAGELLAN_3D_CONTROLLER", L"", WS_POPUP, 0, 0, 0, 0, nullptr,
                                nullptr, wc.hInstance, &state);
    if (!hwnd) {
        std::fprintf(stderr, "CreateWindow failed: %lu\n", GetLastError());
        return 3;
    }
    g_ctlWnd = hwnd;
    std::printf("controller window ready: class MAGELLAN_3D_CONTROLLER hwnd=%p\n",
                static_cast<void*>(hwnd));

    SetTimer(hwnd, 1, 16, nullptr);   // 约 60Hz 轮询设备并通知

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    KillTimer(hwnd, 1);
    DestroyWindow(hwnd);
    rpc.join();
    return 0;
}
