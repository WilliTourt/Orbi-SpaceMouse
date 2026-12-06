#include "AppWatcher.h"

#include <windows.h>
#include <psapi.h>

#include <algorithm>

#pragma comment(lib, "user32.lib")

namespace orbi::core {

namespace {

std::string toUtf8(const std::wstring& w)
{
    if (w.empty())
        return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()),
                                nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return {};
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()),
                        s.data(), n, nullptr, nullptr);
    return s;
}

std::string toLower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// 找窗口真正所属的进程（处理 ApplicationFrameHost 包裹的 UWP）
DWORD resolveProcessId(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid)
        return 0;

    wchar_t cls[256] = {};
    GetClassNameW(hwnd, cls, 255);

    if (wcscmp(cls, L"ApplicationFrameWindow") == 0) {
        // UWP：真正的应用窗口是它的子窗口
        HWND child = FindWindowExW(hwnd, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
        if (!child) {
            struct Ctx { HWND h; } ctx{ nullptr };
            EnumChildWindows(hwnd, [](HWND c, LPARAM lp) -> BOOL {
                wchar_t c2[256] = {};
                GetClassNameW(c, c2, 255);
                if (wcscmp(c2, L"Windows.UI.Core.CoreWindow") == 0) {
                    reinterpret_cast<Ctx*>(lp)->h = c;
                    return FALSE;
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(&ctx));
            child = ctx.h;
        }
        if (child) {
            DWORD pid2 = 0;
            GetWindowThreadProcessId(child, &pid2);
            if (pid2)
                return pid2;
        }
    }
    return pid;
}

}  // namespace

ForegroundApp AppWatcher::query() const
{
    ForegroundApp out;

    HWND hwnd = GetForegroundWindow();
    if (!hwnd)
        return out;

    const DWORD pid = resolveProcessId(hwnd);
    if (!pid)
        return out;

    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc)
        return out;

    wchar_t path[1024] = {};
    DWORD   len = 1024;
    if (QueryFullProcessImageNameW(proc, 0, path, &len) && len > 0) {
        out.exePath = toUtf8(std::wstring(path, len));

        // 取文件名
        const size_t slash = out.exePath.find_last_of("\\/");
        out.exeName = (slash == std::string::npos) ? out.exePath
                                                   : out.exePath.substr(slash + 1);
        out.exeName = toLower(out.exeName);
    }
    CloseHandle(proc);

    wchar_t title[512] = {};
    if (GetWindowTextW(hwnd, title, 511))
        out.title = toUtf8(title);

    out.valid = !out.exeName.empty();
    return out;
}

}  // namespace orbi::core
