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
#include <cstdlib>
extern "C" void* __cdecl MIDL_user_allocate(size_t n) { return std::malloc(n); }
extern "C" void __cdecl MIDL_user_free(void* p) { std::free(p); }

#include <windows.h>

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
constexpr float    kDefaultGain  = -36.0f;
constexpr float    kMotionEps    = 0.02f;        // 进入"运动中"的阈值
constexpr float    kIdleEps      = 0.020f;       // 退出"运动中"的阈值（迟滞，防止抖）
constexpr int      kIdleFrames   = 2;           // 连续这么多帧才算真的停了（约 240ms）

float g_gain = kDefaultGain;
ULONGLONG g_lastGainRead = 0;

static void reloadGain()
{
    const ULONGLONG now = GetTickCount64();
    if (now - g_lastGainRead < 250)
        return;
    g_lastGainRead = now;
    char dir[MAX_PATH] = {};
    if (!GetEnvironmentVariableA("APPDATA", dir, MAX_PATH))
        return;
    char path[MAX_PATH * 2];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\Orbi\\catia-gain.txt", dir);
    FILE* f = nullptr;
    if (fopen_s(&f, path, "r") != 0 || !f)
        return;
    float v = 0.0f;
    if (fscanf_s(f, "%f", &v) == 1 && std::fabs(v) > 0.001f && std::fabs(v) < 4096.0f && v != g_gain) {
        g_gain = v;
        std::printf("gain updated from file: %.3f\n", v);
    }
    fclose(f);
}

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

    if (msg == WM_COPYDATA && lp) {
        const auto* cds = reinterpret_cast<const COPYDATASTRUCT*>(lp);
        std::printf("WM_COPYDATA dwData=0x%llX cbData=%lu data=", (unsigned long long)cds->dwData, (unsigned long)cds->cbData);
        const auto* bytes = reinterpret_cast<const unsigned char*>(cds->lpData);
        for (DWORD i = 0; i < cds->cbData && i < 64; ++i) std::printf("%02X", bytes[i]);
        std::printf("\n");
        return 1;
    }

    if (msg == g_ctrl->command) {
        std::printf("CommandEvent wp=0x%llX lp=0x%llX\n", (unsigned long long)wp, (unsigned long long)lp);
    }

    // 先把 client 报到这件事记下来，其余交给公共过程
    if (g_ctrl && msg == g_ctrl->command && (wp == 0x6c2f || wp == 0x6c3a)) {
        HWND client = reinterpret_cast<HWND>(lp);
        DWORD owner = 0;
        // CATIA also sends a teardown 0x6C2F whose lParam is the controller
        // window itself (0x1802F17A0). Only valid windows owned by the client
        // process are CATIA's hidden "Space Target" window.
        if (client && client != g_ctlWnd &&
            GetWindowThreadProcessId(client, &owner) && owner != GetCurrentProcessId() &&
            (g_ctrl->cad_pid == 0 || owner == g_ctrl->cad_pid)) {
            bool changed = (g_ctrl->client != client) || !g_sawClient;
            g_ctrl->client = client;
            if (changed) {
                g_sawClient = true;
                std::printf("plugin checked in: command=0x%04X client HWND=%p (pid %lu)\n",
                            static_cast<unsigned>(wp), static_cast<void*>(client),
                            static_cast<unsigned long>(owner));
            }
            if (wp == 0x6c2f) {
                // Reply "6 axes, 2 buttons" to the client window.
                PostMessageW(client, g_ctrl->command, 0x6C39, MAKELPARAM(6, 2));
                std::printf("  -> sent CommandEvent(0x6C39, MAKELPARAM(6,2)) to %p\n", static_cast<void*>(client));
            }
        }
        return 0;
    }

    return space_mouse::controller_proc(hwnd, msg, wp, lp);
}

}  // namespace

// ---------------------------------------------------------------------------
//  RPC 接口实现
// ---------------------------------------------------------------------------

static bool sampleMode;

static unsigned usernameHash()
{
    char name[256] = {};
    DWORD size = sizeof(name);
    if (!GetUserNameA(name, &size))
        return 0xab42fe12u;
    unsigned hash = 0;
    for (unsigned i = 0; name[i] != 0; ++i)
        hash += (unsigned)(int)(signed char)name[i] << (i & 31);
    return hash;
}

void Op0(long* a, long* b, long* c, long* d)
{
    *a = *b = *c = *d = 0;
    std::printf("RPC Op0 -> 0,0,0,0\n");
}

void Op1(long* a)
{
    // CATIA treats the Op1 result as the controller window handle: it later
    // PostMessage()s CommandEvent(0x6C2F/0x6C3A) to it.
    *a = (long)(intptr_t)g_ctlWnd;
    std::printf("RPC Op1 -> hwnd 0x%08X\n", (unsigned)*a);
}

void Op2(long a, long b)
{
    std::printf("RPC Op2(%ld,%ld)\n", a, b);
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

    reloadGain();
    for (int i = 0; i < 6; ++i) {
        const float value = s->axis[i] * g_gain;
        axes[i] = std::isfinite(value)
            ? static_cast<short>(std::clamp(value, -32768.0f, 32767.0f)) : 0;
    }

    // 自续：读完立刻告诉插件「还有新的」。
    // 这样整条链路由插件自己的处理速度驱动，不用等 16ms 的定时器，
    // 省掉一轮「数据在等通知」的延迟。插件会合并排队消息，多发不会积压。
    static int tick = 0;
    if ((tick++ % 40) == 0 || tick <= 5) {
        std::printf("ReadAxes %6d %6d %6d %6d %6d %6d   (conn=%d seq=%u)\n", axes[0], axes[1],
                    axes[2], axes[3], axes[4], axes[5], (s->flags & kFlagConnect) ? 1 : 0, s->seq);
    }
}

void Op4(long aIn, long bIn, long cIn, long* out)
{
    const unsigned a = (unsigned)aIn, b = (unsigned)bIn, c = (unsigned)cIn;
    const unsigned U = usernameHash();
    const unsigned edx = U * b;
    const unsigned r9 = (b & 0x44881111u) ? ~b : ~c;
    const unsigned r10 = (a & 0x12481248u) ? ~U : U;
    const unsigned r11 = c * b;
    const unsigned r8 = (b & 0x01100001u) ? edx : (r11 * a);
    unsigned ecx = U + 1u;
    ecx += a * 0x2ab23847u;
    ecx *= a;
    ecx += (a & 0x34505830u) ? 0x23ab2948u : 0x7fe44238u;
    ecx += (c & 0xff00ff00u) ? 0xabef8937u : 0x44787434u;
    ecx -= b * 0x4b4c9c9cu;
    ecx -= c * 0x514396c8u;
    ecx += (unsigned)((int)a >> 7);
    ecx += r9 + r11 + r8 + r10;
    const unsigned d = edx - 0xc8c68cu + ecx;
    *out = (long)d;
    static unsigned counter = 0;
    if ((counter++ % 20u) == 0u)
        std::printf("RPC Op4(0x%08X,0x%08X,0x%08X) U=0x%08X -> 0x%08X\n", a, b, c, U, d);
}

// ---------------------------------------------------------------------------

int wmain(int argc, wchar_t** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    DWORD cadPid = 0;

    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"--sample") == 0)
            sampleMode = true;
        else if ((std::wcscmp(argv[i], L"--cad-pid") == 0 ||
                  std::wcscmp(argv[i], L"--sw-pid") == 0) && i + 1 < argc)
            cadPid = static_cast<DWORD>(_wtoi(argv[++i]));
        else if (std::wcscmp(argv[i], L"--gain") == 0 && i + 1 < argc)
            g_gain = static_cast<float>(_wtof(argv[++i]));
        else
            wcscpy_s(g_endpoint, argv[i]);
    }

    if (cadPid == 0)
        std::puts("CATIA is not running yet; the controller window will accept the first client that checks in");
    std::printf("target CATIA pid = %lu\n", static_cast<unsigned long>(cadPid));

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
    state.cad_pid = cadPid;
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
