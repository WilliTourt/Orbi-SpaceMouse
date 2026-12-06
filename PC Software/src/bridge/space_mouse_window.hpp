#ifndef SPACE_MOUSE_WINDOW_HPP
#define SPACE_MOUSE_WINDOW_HPP

#include <windows.h>

namespace space_mouse {

// Keep this object alive until WM_NCDESTROY. Use it on the window thread.
struct Controller {
    DWORD cad_pid;
    UINT command = RegisterWindowMessageW(L"CommandEvent");
    UINT motion = RegisterWindowMessageW(L"MotionEvent");
    HWND client = nullptr;

    // Call after publishing a coherent sample to the RPC server.
    bool notify_motion(bool moving) const {
        DWORD owner = 0;
        if (!client || !GetWindowThreadProcessId(client, &owner) || owner != cad_pid)
            return false;
        return PostMessageW(client, motion, moving ? 1 : 0, 0) != FALSE;
    }
};

inline LRESULT CALLBACK controller_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto *state = reinterpret_cast<Controller *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (state && msg == state->command && (wp == 0x6c2f || wp == 0x6c3a)) {
        HWND client = reinterpret_cast<HWND>(lp);
        DWORD owner = 0;
        if (client && GetWindowThreadProcessId(client, &owner) && owner == state->cad_pid)
            state->client = client;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

inline HWND create_controller(Controller &state) {
    constexpr wchar_t class_name[] = L"MAGELLAN_3D_CONTROLLER";
    if (!state.command || !state.motion || !state.cad_pid) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    if (FindWindowW(class_name, nullptr)) {
        SetLastError(ERROR_ALREADY_EXISTS);
        return nullptr;
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = controller_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = class_name;
    if (!RegisterClassW(&wc)) {
        WNDCLASSW previous{};
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS ||
            !GetClassInfoW(wc.hInstance, class_name, &previous) ||
            previous.lpfnWndProc != controller_proc)
            return nullptr;
    }
    return CreateWindowExW(0, class_name, L"", WS_POPUP, 0, 0, 0, 0,
                           nullptr, nullptr, wc.hInstance, &state);
}
} // namespace space_mouse
#endif
