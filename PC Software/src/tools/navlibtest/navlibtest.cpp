// ============================================================================
//  TDxNavLib.dll 的离线自检
//
//  假扮一个「和 KiCad 同款」的客户端：注册同样的属性回调，喂一段合成运动，
//  检查相机有没有按预期动、有没有 NaN、枢轴有没有被正确带走。
//  不需要 KiCad，也不需要真设备。
// ============================================================================

#include "../../navlib/navlib_api.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace orbi::navlib;

namespace {

struct FakeCamera
{
    double eye[3]   = { 0.0, 0.0, 10.0 };
    double pivot[3] = { 0.0, 0.0, 0.0 };
    double right[3] = { 1.0, 0.0, 0.0 };
    double up[3]    = { 0.0, 1.0, 0.0 };
    double back[3]  = { 0.0, 0.0, 1.0 };

    bool   lastMotion = false;
    int    motionStarts = 0;
    int    cameraWrites = 0;
    int    pivotWrites = 0;
};

FakeCamera* cameraOf(param_t param)
{
    return reinterpret_cast<FakeCamera*>(static_cast<std::uintptr_t>(param));
}

void putMatrix(const FakeCamera& camera, matrix_t& out)
{
    auto put = [&](int row, int column, double value) { out.m[column * 4 + row] = value; };
    put(0, 0, camera.right[0]); put(1, 0, camera.right[1]); put(2, 0, camera.right[2]); put(3, 0, 0.0);
    put(0, 1, camera.up[0]);    put(1, 1, camera.up[1]);    put(2, 1, camera.up[2]);    put(3, 1, 0.0);
    put(0, 2, camera.back[0]);  put(1, 2, camera.back[1]);  put(2, 2, camera.back[2]);  put(3, 2, 0.0);
    put(0, 3, camera.eye[0]);   put(1, 3, camera.eye[1]);   put(2, 3, camera.eye[2]);   put(3, 3, 1.0);
}

void takeMatrix(FakeCamera& camera, const matrix_t& in)
{
    auto at = [&](int row, int column) { return in.m[column * 4 + row]; };
    for (int axis = 0; axis < 3; ++axis) {
        camera.right[axis] = at(axis, 0);
        camera.up[axis]    = at(axis, 1);
        camera.back[axis]  = at(axis, 2);
        camera.eye[axis]   = at(axis, 3);
    }
}

long getMatrix(const param_t param, const property_t, value_t* value)
{
    FakeCamera* camera = cameraOf(param);
    if (!camera || !value)
        return makeResultCode(errc::invalid_argument);
    value->type = matrix_type;
    putMatrix(*camera, value->storage.matrix);
    return 0;
}

long setMatrix(const param_t param, const property_t, const value_t* value)
{
    FakeCamera* camera = cameraOf(param);
    if (!camera || !value || value->type != matrix_type)
        return makeResultCode(errc::invalid_argument);
    takeMatrix(*camera, value->storage.matrix);
    ++camera->cameraWrites;
    return 0;
}

long getPivot(const param_t param, const property_t, value_t* value)
{
    FakeCamera* camera = cameraOf(param);
    if (!camera || !value)
        return makeResultCode(errc::invalid_argument);
    value->type = point_type;
    value->storage.point = { camera->pivot[0], camera->pivot[1], camera->pivot[2] };
    return 0;
}

long setPivot(const param_t param, const property_t, const value_t* value)
{
    FakeCamera* camera = cameraOf(param);
    if (!camera || !value || value->type != point_type)
        return makeResultCode(errc::invalid_argument);
    camera->pivot[0] = value->storage.point.x;
    camera->pivot[1] = value->storage.point.y;
    camera->pivot[2] = value->storage.point.z;
    ++camera->pivotWrites;
    return 0;
}

long getBoolTrue(const param_t, const property_t, value_t* value)
{
    value->type = bool_type;
    value->storage.boolean = 1u;
    return 0;
}

long getPerspective(const param_t, const property_t, value_t* value)
{
    value->type = bool_type;
    value->storage.boolean = 1u;
    return 0;
}

long getFov(const param_t, const property_t, value_t* value)
{
    value->type = double_type;
    value->storage.real64 = 0.6;
    return 0;
}

long getModelExtents(const param_t, const property_t, value_t* value)
{
    value->type = box_type;
    value->storage.box = { -5, -5, -5, 5, 5, 5 };
    return 0;
}

long setMotion(const param_t param, const property_t, const value_t* value)
{
    FakeCamera* camera = cameraOf(param);
    if (!camera || !value || value->type != bool_type)
        return makeResultCode(errc::invalid_argument);
    const bool on = value->storage.boolean != 0;
    if (on && !camera->lastMotion)
        ++camera->motionStarts;
    camera->lastMotion = on;
    return 0;
}

long accept(const param_t, const property_t, const value_t*)
{
    return 0;
}

struct Writer
{
    HANDLE map = nullptr;
    unsigned char* view = nullptr;

    bool open(const char* name)
    {
        const std::string full = std::string("Local\\") + name;
        map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 4096, full.c_str());
        if (!map)
            return false;
        view = static_cast<unsigned char*>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 4096));
        return view != nullptr;
    }

    void write(const float axis[6])
    {
        if (!view)
            return;
        auto* magic   = reinterpret_cast<std::uint32_t*>(view + 0);
        auto* version = reinterpret_cast<std::uint32_t*>(view + 4);
        auto* flags   = reinterpret_cast<std::uint32_t*>(view + 12);
        auto* values  = reinterpret_cast<float*>(view + 16);
        *magic   = 0x4F524249u;
        *version = 1u;
        *flags   = 0x3u;   // 已连接 + 输出打开
        for (int index = 0; index < 6; ++index)
            values[index] = axis[index];
        MemoryBarrier();
    }

    ~Writer()
    {
        if (view)
            UnmapViewOfFile(view);
        if (map)
            CloseHandle(map);
    }
};

double distanceToPivot(const FakeCamera& camera)
{
    const double dx = camera.eye[0] - camera.pivot[0];
    const double dy = camera.eye[1] - camera.pivot[1];
    const double dz = camera.eye[2] - camera.pivot[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// 控制台程序也有消息队列；WM_TIMER 要靠它派发
void pumpMessages(DWORD milliseconds)
{
    MSG message;
    const DWORD deadline = GetTickCount() + milliseconds;
    while (GetTickCount() < deadline) {
        if (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        } else {
            Sleep(1);
        }
    }
}

}  // namespace

int main()
{
    const char* stateName = "OrbiRuntimeTest";
    SetEnvironmentVariableA("ORBI_NAVLIB_STATE", stateName);
    SetEnvironmentVariableA("ORBI_NAVLIB_TRACE", "1");

    Writer writer;
    if (!writer.open(stateName)) {
        std::printf("无法创建共享内存\n");
        return 2;
    }

    FakeCamera camera;

    // 和 KiCad 的 3D 查看器注册同一批属性
    const accessor_t accessors[] = {
        { "view.affine", getMatrix, setMatrix, reinterpret_cast<param_t>(&camera) },
        { "pivot.position", getPivot, setPivot, reinterpret_cast<param_t>(&camera) },
        { "view.perspective", getPerspective, nullptr, reinterpret_cast<param_t>(&camera) },
        { "view.rotatable", getBoolTrue, nullptr, reinterpret_cast<param_t>(&camera) },
        { "view.fov", getFov, nullptr, reinterpret_cast<param_t>(&camera) },
        { "model.extents", getModelExtents, nullptr, reinterpret_cast<param_t>(&camera) },
        { "motion", nullptr, setMotion, reinterpret_cast<param_t>(&camera) },
        { "transaction", nullptr, accept, reinterpret_cast<param_t>(&camera) },
    };

    HINSTANCE library = LoadLibraryA("TDxNavLib.dll");
    if (!library) {
        std::printf("加载 TDxNavLib.dll 失败（错误 %lu）\n", GetLastError());
        return 2;
    }

    auto create = reinterpret_cast<long(__cdecl*)(nlHandle_t*, const char*, const accessor_t*,
                                                   std::size_t, const nlCreateOptions_t*)>(
        GetProcAddress(library, "NlCreate"));
    auto close = reinterpret_cast<long(__cdecl*)(nlHandle_t)>(GetProcAddress(library, "NlClose"));
    auto read  = reinterpret_cast<long(__cdecl*)(nlHandle_t, property_t, value_t*)>(
        GetProcAddress(library, "NlReadValue"));

    if (!create || !close || !read) {
        std::printf("取不到导出函数\n");
        return 2;
    }

    nlHandle_t handle = 0;
    const long created = create(&handle, "OrbiNavlibTest", accessors,
                                sizeof(accessors) / sizeof(accessors[0]), nullptr);
    if (created != 0 || handle == 0) {
        std::printf("NlCreate 失败：%ld\n", created);
        return 2;
    }
    std::printf("NlCreate 成功，handle=%llu\n", static_cast<unsigned long long>(handle));

    const double startDistance = distanceToPivot(camera);
    const double startEye[3] = { camera.eye[0], camera.eye[1], camera.eye[2] };

    // ---- 阶段 A：推 X，应该整体平移，枢轴跟着走，距离不变 ----
    float axis[6] = { 0, 0, 0, 0, 0, 0 };
    for (int step = 0; step < 60; ++step) {
        axis[0] = 0.8f;
        writer.write(axis);
        pumpMessages(10);
    }
    const double afterPanDistance = distanceToPivot(camera);
    const double panDeltaX = camera.eye[0] - startEye[0];
    const double pivotMovedX = camera.pivot[0];

    // ---- 阶段 B：推 Y，应该靠近枢轴，距离变小 ----
    for (int step = 0; step < 40; ++step) {
        axis[0] = 0.0f;
        axis[1] = 0.8f;
        writer.write(axis);
        pumpMessages(10);
    }
    const double afterZoomDistance = distanceToPivot(camera);

    // ---- 阶段 C：扭 Rz，应该绕枢轴转，距离不变 ----
    const double beforeRotate[3] = { camera.eye[0], camera.eye[1], camera.eye[2] };
    for (int step = 0; step < 40; ++step) {
        axis[1] = 0.0f;
        axis[5] = 0.8f;
        writer.write(axis);
        pumpMessages(10);
    }
    const double afterRotateDistance = distanceToPivot(camera);

    // ---- 阶段 D：回中，应该收到 motion=false ----
    axis[5] = 0.0f;
    for (int step = 0; step < 20; ++step) {
        writer.write(axis);
        pumpMessages(10);
    }

    bool motionFlag = true;
    value_t motionValue{};
    if (read(handle, "motion", &motionValue) == 0)
        motionFlag = motionValue.storage.boolean != 0;

    close(handle);

    // ---- 判定 ----
    const double panError = std::fabs(panDeltaX - pivotMovedX);
    const double eyeMoved = std::hypot(camera.eye[0] - beforeRotate[0], camera.eye[2] - beforeRotate[2]);

    std::printf("相机写入次数：%d，枢轴写入次数：%d，运动段数：%d\n",
                camera.cameraWrites, camera.pivotWrites, camera.motionStarts);
    std::printf("平移：eye.x 位移 %.3f，枢轴位移 %.3f，偏差 %.3f，距离 %.3f -> %.3f\n",
                panDeltaX, pivotMovedX, panError, startDistance, afterPanDistance);
    std::printf("推拉：距离 %.3f -> %.3f\n", afterPanDistance, afterZoomDistance);
    std::printf("旋转：距离变化 %.3f，eye 移动 %.3f\n",
                afterRotateDistance - afterZoomDistance, eyeMoved);
    std::printf("回中后 motion=%d\n", motionFlag ? 1 : 0);

    int failures = 0;
    auto check = [&](bool condition, const char* message) {
        if (!condition) {
            ++failures;
            std::printf("[失败] %s\n", message);
        } else {
            std::printf("[通过] %s\n", message);
        }
    };

    check(camera.cameraWrites > 20, "相机被持续写入");
    check(std::fabs(panDeltaX) > 1e-3, "推 X 时相机横向移动");
    check(panError < std::fabs(panDeltaX) * 0.05 + 1e-4, "平移时枢轴跟随相机");
    check(std::fabs(afterPanDistance - startDistance) < 1e-3, "平移不改变到枢轴的距离");
    check(afterZoomDistance < afterPanDistance - 1e-3, "推 Y 时相机靠近枢轴（缩放）");
    check(std::fabs(afterRotateDistance - afterZoomDistance) < 1e-3, "旋转不改变到枢轴的距离");
    check(eyeMoved > 1e-3, "扭 Rz 时相机绕枢轴转动");
    check(!motionFlag, "回中后 motion 复位");
    check(std::isfinite(camera.eye[0]) && std::isfinite(camera.eye[1]) && std::isfinite(camera.eye[2]),
          "相机数值没有 NaN");

    std::printf(failures == 0 ? "\n全部通过\n" : "\n有 %d 项失败\n", failures);
    FreeLibrary(library);
    return failures == 0 ? 0 : 1;
}
