#include "navlib_shim.h"
#include "navlib_log.h"

#include <windows.h>

#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace orbi::navlib {

// ============================================================================
//  连接表
// ============================================================================

namespace {

std::mutex& registryMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::unordered_map<nlHandle_t, std::shared_ptr<Connection>>& registry()
{
    static std::unordered_map<nlHandle_t, std::shared_ptr<Connection>> table;
    return table;
}

nlHandle_t nextHandle()
{
    static nlHandle_t value = 1;
    return value++;
}

// 属性类型表（和 3Dconnexion 公开头文件里的 propertyDescription 一致）
struct PropertyInfo
{
    const char* name;
    PropertyType type;
};

const PropertyInfo kProperties[] = {
    { "active", bool_type },
    { "focus", bool_type },
    { "motion", bool_type },
    { "coordinateSystem", matrix_type },
    { "device.present", bool_type },
    { "events.keyPress", long_type },
    { "events.keyRelease", long_type },
    { "transaction", long_type },
    { "frame.time", double_type },
    { "frame.timingSource", long_type },
    { "view.affine", matrix_type },
    { "view.constructionPlane", plane_type },
    { "view.extents", box_type },
    { "view.fov", float_type },
    { "view.frustum", frustum_type },
    { "view.perspective", bool_type },
    { "view.rotatable", bool_type },
    { "view.target", point_type },
    { "views.front", matrix_type },
    { "pivot.position", point_type },
    { "pivot.user", bool_type },
    { "pivot.visible", bool_type },
    { "hit.lookfrom", point_type },
    { "hit.direction", vector_type },
    { "hit.aperture", float_type },
    { "hit.lookat", point_type },
    { "hit.selectionOnly", bool_type },
    { "selection.affine", matrix_type },
    { "selection.empty", bool_type },
    { "selection.extents", box_type },
    { "model.extents", box_type },
    { "pointer.position", point_type },
    { "commands.tree", actionnodeexptr_type },
    { "commands.activeSet", string_type },
    { "commands.activeCommand", string_type },
    { "images", imagearray_type },
    { "settings", string_type },
    { "settings.changed", long_type },
};

}  // namespace

unsigned long long nowMilliseconds()
{
    return static_cast<unsigned long long>(GetTickCount64());
}

bool Connection::hasProperty(const char* name) const
{
    if (!name)
        return false;
    for (const auto& accessor : accessors) {
        if (accessor.name && std::strcmp(accessor.name, name) == 0)
            return true;
    }
    return false;
}

long Connection::getRaw(const char* name, value_t& value) const
{
    if (!name)
        return makeResultCode(errc::invalid_argument);

    for (const auto& accessor : accessors) {
        if (!accessor.name || std::strcmp(accessor.name, name) != 0)
            continue;
        if (!accessor.get)
            return makeResultCode(errc::invalid_operation);

        std::memset(&value, 0, sizeof(value));
        value.type = auto_type;
        return accessor.get(accessor.param, accessor.name, &value);
    }
    return makeResultCode(errc::property_not_found);
}

long Connection::setRaw(const char* name, const value_t& value) const
{
    if (!name)
        return makeResultCode(errc::invalid_argument);

    for (const auto& accessor : accessors) {
        if (!accessor.name || std::strcmp(accessor.name, name) != 0)
            continue;
        if (!accessor.set)
            return makeResultCode(errc::invalid_operation);
        return accessor.set(accessor.param, accessor.name, &value);
    }
    return makeResultCode(errc::property_not_found);
}

bool Connection::get(const char* name, value_t& value) const
{
    return getRaw(name, value) == 0;
}

bool Connection::set(const char* name, const value_t& value) const
{
    return setRaw(name, value) == 0;
}

void registerConnection(const std::shared_ptr<Connection>& connection)
{
    if (!connection)
        return;
    std::lock_guard<std::mutex> lock(registryMutex());
    registry()[connection->handle] = connection;
}

void unregisterConnection(nlHandle_t handle)
{
    std::lock_guard<std::mutex> lock(registryMutex());
    registry().erase(handle);
}

std::shared_ptr<Connection> connectionByHandle(nlHandle_t handle)
{
    std::lock_guard<std::mutex> lock(registryMutex());
    const auto iter = registry().find(handle);
    return iter == registry().end() ? nullptr : iter->second;
}

std::shared_ptr<Connection> connectionByWindow(HWND window)
{
    std::lock_guard<std::mutex> lock(registryMutex());
    for (const auto& item : registry()) {
        if (item.second && item.second->window == window)
            return item.second;
    }
    return nullptr;
}

std::shared_ptr<Connection> newestConnection()
{
    std::lock_guard<std::mutex> lock(registryMutex());
    std::shared_ptr<Connection> newest;
    for (const auto& item : registry()) {
        if (!item.second)
            continue;
        if (!newest || item.second->handle > newest->handle)
            newest = item.second;
    }
    return newest;
}

bool anyConnectionFocused()
{
    std::lock_guard<std::mutex> lock(registryMutex());
    for (const auto& item : registry()) {
        if (item.second && (item.second->focus || item.second->active))
            return true;
    }
    return false;
}

// ============================================================================
//  隐藏窗口 + 定时器
//
//  所有回调都必须在应用 UI 线程上跑：KiCad 的 SetCameraMatrix 会直接动相机、
//  请求重绘，跨线程调用迟早出事。所以用消息窗口 + WM_TIMER 当心跳。
// ============================================================================

namespace {

LRESULT CALLBACK navlibWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_TIMER) {
        auto connection = connectionByWindow(window);
        if (connection && !connection->ticking) {
            connection->ticking = true;
            try {
                runFrame(*connection);
            } catch (...) {
                logLine("runFrame 抛出异常，已吞掉");
            }
            connection->ticking = false;
        }
        return 0;
    }
    return DefWindowProcA(window, message, wparam, lparam);
}

HMODULE moduleFromAddress()
{
    HMODULE module = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                           | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(&navlibWindowProc), &module);
    return module;
}

bool ensureWindowClass()
{
    static const bool ready = [] {
        WNDCLASSEXA windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.lpfnWndProc = navlibWindowProc;
        windowClass.hInstance = moduleFromAddress();
        windowClass.lpszClassName = "OrbiNavlibWindow";
        const ATOM atom = RegisterClassExA(&windowClass);
        if (!atom && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            logLine("RegisterClassEx 失败");
            return false;
        }
        return true;
    }();
    return ready;
}

HWND createMessageWindow()
{
    if (!ensureWindowClass())
        return nullptr;

    return CreateWindowExA(0, "OrbiNavlibWindow", "Orbi navlib", 0, 0, 0, 0, 0,
                           HWND_MESSAGE, nullptr, moduleFromAddress(), nullptr);
}

}  // namespace

// ============================================================================
//  导出函数
// ============================================================================

extern "C" {

__declspec(dllexport) long __cdecl NlCreate(nlHandle_t* handle, const char* appName,
                                            const accessor_t* accessors, std::size_t accessorCount,
                                            const nlCreateOptions_t* options)
{
    if (!handle)
        return makeResultCode(errc::invalid_argument);
    *handle = 0;

    if (!accessors && accessorCount > 0)
        return makeResultCode(errc::invalid_argument);

    try {
        auto connection = std::make_shared<Connection>();
        connection->handle  = nextHandle();
        connection->appName = appName ? appName : "(未命名)";

        if (accessors && accessorCount > 0)
            connection->accessors.assign(accessors, accessors + accessorCount);

        if (options) {
            if (options->options & option_row_major)
                connection->columnMajor = false;
            logFormat("NlCreate：%s，选项 0x%X，多线程=%d", connection->appName.c_str(),
                      options->options, int(options->multithreaded));
        } else {
            logFormat("NlCreate：%s", connection->appName.c_str());
        }

        for (std::size_t index = 0; index < connection->accessors.size(); ++index) {
            const accessor_t& accessor = connection->accessors[index];
            logFormat("  属性[%zu] %-22s 读=%s 写=%s", index,
                      accessor.name ? accessor.name : "(null)",
                      accessor.get ? "是" : "否", accessor.set ? "是" : "否");
        }

        connection->window = createMessageWindow();
        if (connection->window) {
            connection->timer = SetTimer(connection->window, 1, 8, nullptr);
        } else {
            logLine("消息窗口创建失败，这个视图不会响应导航");
        }

        registerConnection(connection);
        *handle = connection->handle;
        return 0;
    } catch (...) {
        logLine("NlCreate 抛出异常");
        return makeResultCode(errc::not_enough_memory);
    }
}

__declspec(dllexport) long __cdecl NlClose(nlHandle_t handle)
{
    auto connection = connectionByHandle(handle);
    if (!connection)
        return makeResultCode(errc::invalid_operation);

    if (connection->timer && connection->window) {
        KillTimer(connection->window, connection->timer);
        connection->timer = 0;
    }
    if (connection->window) {
        DestroyWindow(connection->window);
        connection->window = nullptr;
    }

    unregisterConnection(handle);
    logFormat("NlClose：%s", connection->appName.c_str());
    return 0;
}

__declspec(dllexport) long __cdecl NlReadValue(nlHandle_t handle, property_t name, value_t* value)
{
    if (!value || !name)
        return makeResultCode(errc::invalid_argument);

    auto connection = connectionByHandle(handle);
    if (!connection)
        return makeResultCode(errc::invalid_operation);

    value->type = unknown_type;

    if (std::strcmp(name, "motion") == 0) {
        value->type = bool_type;
        value->storage.boolean = connection->motion ? 1u : 0u;
        return 0;
    }
    if (std::strcmp(name, "focus") == 0) {
        value->type = bool_type;
        value->storage.boolean = connection->focus ? 1u : 0u;
        return 0;
    }
    if (std::strcmp(name, "active") == 0) {
        value->type = bool_type;
        value->storage.boolean = connection->active ? 1u : 0u;
        return 0;
    }
    if (std::strcmp(name, "transaction") == 0) {
        value->type = long_type;
        value->storage.integer = connection->transaction;
        return 0;
    }

    logTrace("NlReadValue 未支持：%s", name);
    return makeResultCode(errc::property_not_found);
}

__declspec(dllexport) long __cdecl NlWriteValue(nlHandle_t handle, property_t name,
                                                const value_t* value)
{
    if (!name || !value)
        return makeResultCode(errc::invalid_argument);

    auto connection = connectionByHandle(handle);
    if (!connection)
        return makeResultCode(errc::invalid_operation);

    if (std::strcmp(name, "focus") == 0 && value->type == bool_type) {
        connection->focus = value->storage.boolean != 0;
        logTrace("focus -> %d", connection->focus ? 1 : 0);
        return 0;
    }
    if (std::strcmp(name, "active") == 0 && value->type == bool_type) {
        connection->active = value->storage.boolean != 0;
        logTrace("active -> %d", connection->active ? 1 : 0);
        return 0;
    }
    if (std::strcmp(name, "motion") == 0 && value->type == bool_type) {
        connection->motion = value->storage.boolean != 0;
        return 0;
    }
    if (std::strcmp(name, "transaction") == 0 && value->type == long_type) {
        connection->transaction = value->storage.integer;
        return 0;
    }

    // 其余（比如 settings.*）照单全收，不干扰应用
    logTrace("NlWriteValue 忽略：%s", name);
    return 0;
}

__declspec(dllexport) PropertyType __cdecl NlGetType(property_t name)
{
    if (!name)
        return unknown_type;

    for (const auto& info : kProperties) {
        if (std::strcmp(info.name, name) == 0)
            return info.type;
    }

    // settings.* 这一族按字符串处理
    if (std::strncmp(name, "settings.", 9) == 0)
        return string_type;

    return unknown_type;
}

}  // extern "C"

}  // namespace orbi::navlib
