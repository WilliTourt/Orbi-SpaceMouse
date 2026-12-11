#pragma once

#include "navlib_api.h"

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

namespace orbi::navlib {

// 一条 navlib 连接 = 应用里的一个视图（3D 查看器、PCB 编辑器各算一个）。
// 应用通过 NlCreate 把自己「读属性 / 写属性」的回调表交进来。
struct Connection
{
    nlHandle_t handle = 0;
    std::string appName;
    std::vector<accessor_t> accessors;
    bool columnMajor = true;      // 默认列主序，应用可以要求行主序

    HWND     window = nullptr;
    UINT_PTR timer  = 0;
    bool     ticking = false;     // 防重入：tick 里调回应用可能又派发消息

    // 应用通过 NlWriteValue 写进来的几项状态
    bool focus = false;
    bool active = false;
    bool motion = false;
    long transaction = 0;

    // 运动状态
    bool               moving = false;
    unsigned long long lastTickMs = 0;
    bool               setFailureLogged = false;
    bool               extentsLogged = false;

    // 3D 视角要有距离上限，否则推着推着就穿进板子里
    double             motionStartDistance = 0.0;
    bool               basisWarned = false;

    // 枢轴按 navlib 的规矩在运动结束时才写一次
    bool               hasPendingPivot = false;
    double             pendingPivot[3] = {0, 0, 0};

    bool get(const char* name, value_t& value) const;
    bool set(const char* name, const value_t& value) const;

    // 原始返回码（0 = 应用接受）。诊断时要看清到底是哪一步被拒。
    long getRaw(const char* name, value_t& value) const;
    long setRaw(const char* name, const value_t& value) const;

    // 调试：这个连接注册了哪些属性
    bool hasProperty(const char* name) const;
};

void registerConnection(const std::shared_ptr<Connection>& connection);
void unregisterConnection(nlHandle_t handle);
std::shared_ptr<Connection> connectionByHandle(nlHandle_t handle);
std::shared_ptr<Connection> connectionByWindow(HWND window);
std::shared_ptr<Connection> newestConnection();
bool anyConnectionFocused();

unsigned long long nowMilliseconds();

// navlib_motion.cpp：所有对应用回调的调用都发生在应用 UI 线程（WM_TIMER 里）
void runFrame(Connection& connection);

}  // namespace orbi::navlib
