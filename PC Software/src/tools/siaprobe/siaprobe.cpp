// ============================================================================
//  siappdll 替身 v4 —— 纯假实现
//
//  前几版的教训：
//    v1 返回 0x80004005 当返回值 → 插件当成对象指针解引用 → 崩
//    v3 转发给原版 → 原版依赖被停掉的服务 → 崩在原版里
//
//  这一版谁都不转发。只做一件事：让插件认为"中间层握手成功"，
//  它就会继续走到真正的数据通道（RPC），那边是我们自己的服务端。
//
//  按静态分析，插件只用两个调用：
//     factory  槽 0 : (this, "CID_SIAPPDLL_Appext") -> Appext*
//     appext   槽 0 : (this, owner, flags)          -> bool
//  其余槽一律返回 0。
//
//  对象布局：偏移 0 = vtable 指针，后面留足够空间给插件做引用计数。
// ============================================================================

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {

constexpr int kSlots       = 16;
constexpr int kObjectBytes = 256;

void appendLog(const char* fmt, ...)
{
    wchar_t path[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, path);
    wcscat_s(path, MAX_PATH, L"orbi-sia-probe.log");

    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;

    char buf[1024] = {};
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, ap);
    va_end(ap);

    DWORD written = 0;
    WriteFile(file, buf, static_cast<DWORD>(std::strlen(buf)), &written, nullptr);
    WriteFile(file, "\r\n", 2, &written, nullptr);
    CloseHandle(file);
}

// ---------------------------------------------------------------- 假对象

void* g_factoryObj = nullptr;
void* g_appextObj  = nullptr;
void* g_factoryVtbl[kSlots] = {};
void* g_appextVtbl[kSlots]  = {};

void* __fastcall factorySlot0(void* self, const char* cid, void*, void*)
{
    appendLog("  [factory.slot0] self=%p cid=%s", self, cid ? cid : "(null)");
    if (cid && std::strcmp(cid, "CID_SIAPPDLL_Appext") == 0) {
        appendLog("     -> appext=%p", g_appextObj);
        return g_appextObj;
    }
    return nullptr;
}

long __fastcall appextSlot0(void* self, void* owner, long flags, void* d)
{
    appendLog("  [appext.slot0] self=%p owner=%p flags=%ld d=%p -> 1", self, owner, flags, d);
    return 1;   // true：握手成功
}

void* genericSlot(void*, void*, void*, void*, void*)
{
    return nullptr;
}

void buildObjects()
{
    if (g_factoryObj)
        return;

    for (int i = 0; i < kSlots; ++i) {
        g_factoryVtbl[i] = reinterpret_cast<void*>(&genericSlot);
        g_appextVtbl[i]  = reinterpret_cast<void*>(&genericSlot);
    }
    g_factoryVtbl[0] = reinterpret_cast<void*>(&factorySlot0);
    g_appextVtbl[0]  = reinterpret_cast<void*>(&appextSlot0);

    g_factoryObj = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, kObjectBytes);
    g_appextObj  = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, kObjectBytes);

    if (g_factoryObj)
        *reinterpret_cast<void***>(g_factoryObj) = g_factoryVtbl;
    if (g_appextObj)
        *reinterpret_cast<void***>(g_appextObj) = g_appextVtbl;

    appendLog("  [init] factory=%p appext=%p", g_factoryObj, g_appextObj);
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);

        SYSTEMTIME st{};
        GetLocalTime(&st);
        char host[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, host, MAX_PATH);
        appendLog("==== %04u-%02u-%02u %02u:%02u:%02u  host=%s pid=%lu", st.wYear, st.wMonth,
                  st.wDay, st.wHour, st.wMinute, st.wSecond, host, GetCurrentProcessId());
        appendLog("  [probe] attach (fake mode, nothing forwarded)");
    }
    return TRUE;
}

// void* GetFactory(const char* cid) —— 失败必须返回 NULL
extern "C" __declspec(dllexport) void* __fastcall GetFactory(const char* cid)
{
    appendLog("  [probe] GetFactory(cid=%s)", cid ? cid : "(null)");
    buildObjects();

    if (cid && std::strcmp(cid, "CID_SIAPPDLL_Factory") == 0)
        return g_factoryObj;

    appendLog("     (未知 cid，返回 factory 兜底)");
    return g_factoryObj;
}

extern "C" __declspec(dllexport) int __stdcall OrbiSiaProbeMarker()
{
    return 0x4F524249;  // 'ORBI'
}
