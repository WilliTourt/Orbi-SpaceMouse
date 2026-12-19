#include "navlib_shim.h"
#include "navlib_log.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

namespace orbi::navlib {

namespace {

// ------------------------------------------------------------------ 共享内存
//
// 和 OrbiStudio 的 OrbiSharedState 同一份布局（只读）。

struct RuntimeState
{
    std::uint32_t magic;
    std::uint32_t version;
    std::uint32_t seq;
    std::uint32_t flags;
    float         axis[6];
    std::uint32_t buttons;
    float         period;
    std::uint32_t rateHz;
    char          deviceName[64];
};

static_assert(offsetof(RuntimeState, axis) == 16, "共享内存布局不对");
static_assert(offsetof(RuntimeState, buttons) == 40, "共享内存布局不对");
static_assert(offsetof(RuntimeState, period) == 44, "共享内存布局不对");
static_assert(offsetof(RuntimeState, deviceName) == 52, "共享内存布局不对");

constexpr std::uint32_t kStateMagic   = 0x4F524249u;
constexpr std::uint32_t kFlagConnected = 1u << 0;

class StateReader
{
public:
    bool read(RuntimeState& out)
    {
        const unsigned long long now = nowMilliseconds();

        if (!m_view) {
            if (now - m_lastTry < 500)
                return false;
            m_lastTry = now;
            if (!open())
                return false;
        }

        const auto* source = static_cast<const RuntimeState*>(m_view);
        if (source->magic != kStateMagic) {
            close();
            return false;
        }

        std::memcpy(&out, source, sizeof(RuntimeState));

        // OrbiStudio 重启后旧的共享内存会一直停在那里：序号三秒不动就重开。
        // （我们握着旧句柄时对象不会销毁，所以只能靠序号判活。）
        if (!m_hasSeq || out.seq != m_lastSeq) {
            m_hasSeq = true;
            m_lastSeq = out.seq;
            m_lastChangeMs = now;
        } else if (now - m_lastChangeMs > 3000) {
            logLine("共享内存三秒没有更新，重新打开");
            close();
            m_hasSeq = false;
            m_lastTry = 0;
            return false;
        }
        return true;
    }

private:
    bool open()
    {
        close();

        std::string name = "OrbiRuntime";
        char overrideName[64] = {};
        if (GetEnvironmentVariableA("ORBI_NAVLIB_STATE", overrideName, sizeof(overrideName)) > 0)
            name = overrideName;

        const std::string full = "Local\\" + name;
        wchar_t wide[128] = {};
        MultiByteToWideChar(CP_UTF8, 0, full.c_str(), -1, wide, 128);

        HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, wide);
        if (!map)
            return false;

        void* view = MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(RuntimeState));
        if (!view) {
            CloseHandle(map);
            return false;
        }

        m_map  = map;
        m_view = view;
        logFormat("共享内存已连接：%s", full.c_str());
        return true;
    }

    void close()
    {
        if (m_view) {
            UnmapViewOfFile(m_view);
            m_view = nullptr;
        }
        if (m_map) {
            CloseHandle(m_map);
            m_map = nullptr;
        }
    }

    HANDLE      m_map = nullptr;
    const void* m_view = nullptr;
    unsigned long long m_lastTry = 0;
    std::uint32_t m_lastSeq = 0;
    bool          m_hasSeq = false;
    unsigned long long m_lastChangeMs = 0;
};

// ------------------------------------------------------------------ 调参
//
// 全部可以用环境变量临时改，方便实测时不用重编译。

struct Tuning
{
    double rotationPerSecond = 1.8;    // 满推时的角速度（弧度/秒）
    double panPerSecond      = 0.7;    // 满推时每秒平移几个屏幕高度
    double zoomPerSecond     = 1.4;    // 满推时的缩放指数
    double deadzone          = 0.03;

    // 实测标定的结果（2026-12-11，KiCad 10 + 这台样机）：
    //   · 设备 Y/Z 与「深度/上下」相反
    //   · 上下方向整体反相
    //   · Ry / Rz 整体反相
    // 环境变量仍然可以覆盖，方便以后换设备。
    double sign[6]           = { 1, -1, 1, 1, -1, -1 };   // X Y Z Rx Ry Rz
    bool   swapDepthUp       = true;
    bool   swapRollYaw       = true;   // 设备 Ry/Rz 互换（实机标定）
};

double readEnv(const char* name, double fallback)
{
    char buffer[32] = {};
    if (GetEnvironmentVariableA(name, buffer, sizeof(buffer)) == 0)
        return fallback;
    return std::atof(buffer);
}

// 调参文件：%APPDATA%\Orbi\navlib.ini
//   [default]      所有软件默认
//   [kicad.exe]    只对某个进程生效
// OrbiStudio 的界面写的就是这个文件，改完重启目标软件生效。
std::string iniPath()
{
    char appData[MAX_PATH] = {};
    if (GetEnvironmentVariableA("APPDATA", appData, MAX_PATH) == 0)
        return {};

    std::string dir = std::string(appData) + "\\Orbi";
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir + "\\navlib.ini";
}

// 当前进程的可执行文件名（小写），用来挑配置节
std::string ownExecutable()
{
    char path[MAX_PATH] = {};
    if (GetModuleFileNameA(nullptr, path, MAX_PATH) == 0)
        return {};

    std::string name(path);
    const std::size_t slash = name.find_last_of("\\/");
    if (slash != std::string::npos)
        name = name.substr(slash + 1);

    for (char& c : name)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return name;
}

void applyTuningKey(Tuning& tune, const std::string& key, double value)
{
    if (key == "signTX")           tune.sign[0] = value;
    else if (key == "signTY")      tune.sign[1] = value;
    else if (key == "signTZ")      tune.sign[2] = value;
    else if (key == "signRX")      tune.sign[3] = value;
    else if (key == "signRY")      tune.sign[4] = value;
    else if (key == "signRZ")      tune.sign[5] = value;
    else if (key == "swapYZ")      tune.swapDepthUp = value != 0.0;
    else if (key == "swapRollYaw") tune.swapRollYaw = value != 0.0;
    else if (key == "rot")         tune.rotationPerSecond = value;
    else if (key == "pan")         tune.panPerSecond = value;
    else if (key == "zoom")        tune.zoomPerSecond = value;
    else if (key == "deadzone")    tune.deadzone = value;
}

void loadTuningIni(const std::string& path, const std::string& exeName, Tuning& tune)
{
    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "r") != 0 || !file)
        return;

    // 先用 [default]，再用本进程那一节覆盖
    bool inDefault = false;
    bool inOwn = false;
    bool sawDefault = false;
    bool sawOwn = false;

    char line[256] = {};
    while (fgets(line, sizeof(line), file)) {
        std::string text(line);

        if (!text.empty() && text.back() == '\n')
            text.pop_back();
        if (!text.empty() && text.back() == '\r')
            text.pop_back();
        if (text.empty() || text[0] == ';' || text[0] == '#')
            continue;

        if (text.front() == '[') {
            const std::size_t end = text.find(']');
            const std::string section = (end == std::string::npos)
                ? text.substr(1)
                : text.substr(1, end - 1);
            inDefault = (section == "default");
            inOwn = (!exeName.empty() && section == exeName);
            sawDefault = sawDefault || inDefault;
            sawOwn = sawOwn || inOwn;
            continue;
        }

        if (!inDefault && !inOwn)
            continue;

        const std::size_t equals = text.find('=');
        if (equals == std::string::npos)
            continue;

        const std::string key = text.substr(0, equals);
        const double value = std::atof(text.c_str() + equals + 1);
        applyTuningKey(tune, key, value);
    }
    std::fclose(file);

    if (!sawDefault && !sawOwn)
        logLine("调参文件里没有 [default]，全部使用内置标定值");
}


const Tuning& tuning()
{
    // 文件时间变了就重读，界面上改完不用重启软件
    static Tuning cached;
    static unsigned long long cachedWriteTime = 0;
    static bool loaded = false;

    const std::string path = iniPath();
    unsigned long long writeTime = 0;
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!path.empty() && GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &info)) {
        writeTime = (static_cast<unsigned long long>(info.ftLastWriteTime.dwHighDateTime) << 32)
                  | info.ftLastWriteTime.dwLowDateTime;
    }

    if (loaded && writeTime == cachedWriteTime)
        return cached;

    Tuning tune;   // 内置标定值（2026-12-11 实机测的）
    const std::string exeName = ownExecutable();

    // KiCad calibration with device-wide inversion disabled.
    if (exeName == "kicad.exe" || exeName == "pcbnew.exe" || exeName == "eeschema.exe") {
        tune.sign[1] = 1;
        tune.sign[2] = -1;
        tune.sign[4] = 1;
        tune.sign[5] = 1;
    }

    // 有 ini 就用 ini 里的覆盖；没有就用代码里的默认值。
    // 默认值以代码为准，ini 只存用户改过的部分。
    if (!path.empty())
        loadTuningIni(path, exeName, tune);

    // 环境变量优先级最高，方便临时试验
    tune.rotationPerSecond = readEnv("ORBI_NAVLIB_ROT", tune.rotationPerSecond);
    tune.panPerSecond      = readEnv("ORBI_NAVLIB_PAN", tune.panPerSecond);
    tune.zoomPerSecond     = readEnv("ORBI_NAVLIB_ZOOM", tune.zoomPerSecond);
    tune.deadzone          = readEnv("ORBI_NAVLIB_DEADZONE", tune.deadzone);
    tune.sign[0] = readEnv("ORBI_NAVLIB_SIGN_TX", tune.sign[0]);
    tune.sign[1] = readEnv("ORBI_NAVLIB_SIGN_TY", tune.sign[1]);
    tune.sign[2] = readEnv("ORBI_NAVLIB_SIGN_TZ", tune.sign[2]);
    tune.sign[3] = readEnv("ORBI_NAVLIB_SIGN_RX", tune.sign[3]);
    tune.sign[4] = readEnv("ORBI_NAVLIB_SIGN_RY", tune.sign[4]);
    tune.sign[5] = readEnv("ORBI_NAVLIB_SIGN_RZ", tune.sign[5]);
    tune.swapDepthUp = readEnv("ORBI_NAVLIB_SWAP_YZ", tune.swapDepthUp ? 1.0 : 0.0) != 0.0;
    tune.swapRollYaw = readEnv("ORBI_NAVLIB_SWAP_ROLLYAW", tune.swapRollYaw ? 1.0 : 0.0) != 0.0;

    cached = tune;
    cachedWriteTime = writeTime;
    loaded = true;
    return cached;
}

bool fakeMode()
{
    static const bool enabled = [] {
        char buffer[8] = {};
        return GetEnvironmentVariableA("ORBI_NAVLIB_FAKE", buffer, sizeof(buffer)) > 0
            && buffer[0] != '0';
    }();
    return enabled;
}

// ------------------------------------------------------------------ 向量数学

struct Vec3
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

inline Vec3 add(const Vec3& a, const Vec3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3 sub(const Vec3& a, const Vec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3 scale(const Vec3& a, double s)   { return { a.x * s, a.y * s, a.z * s }; }
inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline double length(const Vec3& a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalized(const Vec3& a)
{
    const double len = length(a);
    if (len < 1e-9)
        return a;
    return scale(a, 1.0 / len);
}
inline bool finite(const Vec3& a)
{
    return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

struct Camera
{
    Vec3 right;
    Vec3 up;
    Vec3 back;   // 朝向观察者
    Vec3 eye;
};

bool sane(const Camera& camera)
{
    if (!finite(camera.right) || !finite(camera.up) || !finite(camera.back) || !finite(camera.eye))
        return false;
    if (length(camera.right) < 0.5 || length(camera.up) < 0.5 || length(camera.back) < 0.5)
        return false;
    if (length(camera.right) > 2.0 || length(camera.up) > 2.0 || length(camera.back) > 2.0)
        return false;
    return true;
}

// 矩阵是「相机到世界」。KiCad 给的是 view 矩阵的逆。
bool decompose(const matrix_t& matrix, bool columnMajor, Camera& out)
{
    auto at = [&](int row, int column) -> double {
        return columnMajor ? matrix.m[column * 4 + row] : matrix.m[row * 4 + column];
    };

    out.right = { at(0, 0), at(1, 0), at(2, 0) };
    out.up    = { at(0, 1), at(1, 1), at(2, 1) };
    out.back  = { at(0, 2), at(1, 2), at(2, 2) };
    out.eye   = { at(0, 3), at(1, 3), at(2, 3) };
    return sane(out);
}

void compose(const Camera& camera, bool columnMajor, matrix_t& out)
{
    auto put = [&](int row, int column, double value) {
        if (columnMajor)
            out.m[column * 4 + row] = value;
        else
            out.m[row * 4 + column] = value;
    };

    put(0, 0, camera.right.x); put(1, 0, camera.right.y); put(2, 0, camera.right.z); put(3, 0, 0.0);
    put(0, 1, camera.up.x);    put(1, 1, camera.up.y);    put(2, 1, camera.up.z);    put(3, 1, 0.0);
    put(0, 2, camera.back.x);  put(1, 2, camera.back.y);  put(2, 2, camera.back.z);  put(3, 2, 0.0);
    put(0, 3, camera.eye.x);   put(1, 3, camera.eye.y);   put(2, 3, camera.eye.z);   put(3, 3, 1.0);
}

// 绕相机局部轴的旋转：R = Rz * Ry * Rx（小角度近似下无所谓，但保持顺序一致）
void rotationMatrix(double pitch, double yaw, double roll, double out[9])
{
    const double cx = std::cos(pitch), sx = std::sin(pitch);
    const double cy = std::cos(yaw),   sy = std::sin(yaw);
    const double cz = std::cos(roll),  sz = std::sin(roll);

    // Rx
    const double rx[9] = { 1, 0, 0, 0, cx, -sx, 0, sx, cx };
    // Ry
    const double ry[9] = { cy, 0, sy, 0, 1, 0, -sy, 0, cy };
    // Rz
    const double rz[9] = { cz, -sz, 0, sz, cz, 0, 0, 0, 1 };

    auto multiply = [](const double a[9], const double b[9], double result[9]) {
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                result[row * 3 + column] = a[row * 3 + 0] * b[0 * 3 + column]
                                         + a[row * 3 + 1] * b[1 * 3 + column]
                                         + a[row * 3 + 2] * b[2 * 3 + column];
            }
        }
    };

    double temp[9];
    multiply(rz, ry, temp);
    multiply(temp, rx, out);
}

// 世界向量 → 相机局部 → 旋转 → 回到世界
Vec3 rotateInBasis(const Vec3& value, const Camera& camera, const double rotation[9])
{
    const Vec3 local = { dot(value, camera.right), dot(value, camera.up), dot(value, camera.back) };
    const Vec3 rotated = {
        rotation[0] * local.x + rotation[1] * local.y + rotation[2] * local.z,
        rotation[3] * local.x + rotation[4] * local.y + rotation[5] * local.z,
        rotation[6] * local.x + rotation[7] * local.y + rotation[8] * local.z,
    };
    return add(add(scale(camera.right, rotated.x), scale(camera.up, rotated.y)),
               scale(camera.back, rotated.z));
}

// 把相机基重新正交化。读到的矩阵哪怕只有 3° 的剪切，
// 每帧旋转一次就会把它放大到画面炸开。
void orthonormalize(Camera& camera)
{
    camera.right = normalized(camera.right);
    camera.up    = normalized(sub(camera.up, scale(camera.right, dot(camera.up, camera.right))));

    Vec3 back = {
        camera.right.y * camera.up.z - camera.right.z * camera.up.y,
        camera.right.z * camera.up.x - camera.right.x * camera.up.z,
        camera.right.x * camera.up.y - camera.right.y * camera.up.x,
    };
    if (dot(back, camera.back) < 0.0)
        back = scale(back, -1.0);
    camera.back = normalized(back);
}

// ------------------------------------------------------------------ 属性读写

long writeBool(Connection& connection, const char* name, bool value)
{
    value_t variant{};
    variant.type = bool_type;
    variant.storage.boolean = value ? 1u : 0u;
    return connection.setRaw(name, variant);
}

long writeLong(Connection& connection, const char* name, long value)
{
    value_t variant{};
    variant.type = long_type;
    variant.storage.integer = value;
    return connection.setRaw(name, variant);
}

long writeMatrix(Connection& connection, const char* name, const Camera& camera)
{
    value_t variant{};
    variant.type = matrix_type;
    compose(camera, connection.columnMajor, variant.storage.matrix);
    return connection.setRaw(name, variant);
}

long writePoint(Connection& connection, const char* name, const Vec3& point)
{
    value_t variant{};
    variant.type = point_type;
    variant.storage.point = { point.x, point.y, point.z };
    return connection.setRaw(name, variant);
}

long writeBox(Connection& connection, const char* name, const box_t& box)
{
    value_t variant{};
    variant.type = box_type;
    variant.storage.box = box;
    return connection.setRaw(name, variant);
}

void endMotion(Connection& connection)
{
    // navlib 的规矩：枢轴在运动结束时给一次，而不是每帧都写
    if (connection.hasPendingPivot) {
        value_t variant{};
        variant.type = point_type;
        variant.storage.point = { connection.pendingPivot[0], connection.pendingPivot[1],
                                  connection.pendingPivot[2] };
        connection.setRaw("pivot.position", variant);
        connection.hasPendingPivot = false;
    }

    writeBool(connection, "motion", false);
    writeLong(connection, "transaction", 0);
    connection.moving = false;
    logLine("运动结束");
}

}  // namespace

// ------------------------------------------------------------------ 每帧

void runFrame(Connection& connection)
{
    static StateReader reader;
    static const unsigned long long startMs = nowMilliseconds();

    RuntimeState state{};
    double axis[6] = { 0, 0, 0, 0, 0, 0 };

    if (fakeMode()) {
        // 自检用：三条正弦，互相错开。推、拉、转都会来回走，
        // 不会像单向推那样把视图推到姥姥家。
        const double seconds = double(nowMilliseconds() - startMs) / 1000.0;
        axis[0] = 0.60 * std::sin(seconds * 0.9);   // 左右平移
        axis[1] = 0.50 * std::sin(seconds * 0.5);   // 推拉缩放
        axis[5] = 0.60 * std::sin(seconds * 0.7);   // 扭转（只在可旋转视图里生效）
    } else {
        if (!reader.read(state)) {
            if (connection.moving)
                endMotion(connection);
            return;
        }
        // 只认「已连接」。OrbiStudio 的「模拟鼠标」开关是给手势注入用的，
        // navlib 不往系统里塞键鼠，不该受它影响。
        if (!(state.flags & kFlagConnected)) {
            if (connection.moving)
                endMotion(connection);
            return;
        }
        for (int index = 0; index < 6; ++index)
            axis[index] = state.axis[index];
    }

    const Tuning& tune = tuning();
    for (int index = 0; index < 6; ++index)
        axis[index] *= tune.sign[index];

    double peak = 0.0;
    for (double value : axis)
        peak = std::max(peak, std::fabs(value));

    if (peak < tune.deadzone) {
        if (connection.moving)
            endMotion(connection);
        connection.lastTickMs = nowMilliseconds();
        return;
    }

    // 只有拿到焦点的视图才动；都没声明焦点时只让最新创建的那个动
    const bool focused = connection.focus || connection.active;
    if (!focused) {
        if (anyConnectionFocused()) {
            if (connection.moving)
                endMotion(connection);
            return;
        }
        const auto newest = newestConnection();
        if (newest && newest.get() != &connection) {
            if (connection.moving)
                endMotion(connection);
            return;
        }
    }

    const unsigned long long now = nowMilliseconds();
    double dt = connection.lastTickMs ? double(now - connection.lastTickMs) / 1000.0 : 0.02;
    connection.lastTickMs = now;
    dt = std::clamp(dt, 0.001, 0.05);

    // ---- 读当前相机 ----
    value_t affine{};
    if (!connection.get("view.affine", affine) || affine.type != matrix_type)
        return;

    Camera camera;
    if (!decompose(affine.storage.matrix, connection.columnMajor, camera))
        return;

    // 读到的相机基可能带一点点剪切（KiCad 那边也会有小误差）。
    // 不修正的话，每旋转一帧就放大一次，最后画面炸开。
    const double readSkew = dot(camera.up, camera.back);
    if (std::fabs(readSkew) > 0.02 && !connection.basisWarned) {
        connection.basisWarned = true;
        const matrix_t& m = affine.storage.matrix;
        logFormat("相机基有剪切 %.4f：|r|=%.3f |u|=%.3f |b|=%.3f，后面按帧正交化", readSkew,
                  length(camera.right), length(camera.up), length(camera.back));
        logFormat("矩阵 %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f",
                  m.m[0], m.m[1], m.m[2], m.m[3], m.m[4], m.m[5], m.m[6], m.m[7],
                  m.m[8], m.m[9], m.m[10], m.m[11], m.m[12], m.m[13], m.m[14], m.m[15]);
    }

    Vec3 pivot = sub(camera.eye, normalized(camera.back));
    bool havePivot = false;
    value_t pivotValue{};
    if (connection.get("pivot.position", pivotValue) && pivotValue.type == point_type) {
        pivot = { pivotValue.storage.point.x, pivotValue.storage.point.y, pivotValue.storage.point.z };
        havePivot = finite(pivot);
    }
    if (!havePivot)
        pivot = sub(camera.eye, scale(normalized(camera.back), 10.0));

    bool perspective = true;
    value_t perspectiveValue{};
    if (connection.get("view.perspective", perspectiveValue) && perspectiveValue.type == bool_type)
        perspective = perspectiveValue.storage.boolean != 0;

    bool rotatable = false;
    value_t rotatableValue{};
    if (connection.get("view.rotatable", rotatableValue) && rotatableValue.type == bool_type)
        rotatable = rotatableValue.storage.boolean != 0;

    double fov = 0.6;
    value_t fovValue{};
    if (connection.get("view.fov", fovValue)) {
        if (fovValue.type == double_type)
            fov = fovValue.storage.real64;
        else if (fovValue.type == float_type)
            fov = fovValue.storage.real32;
    }
    if (!(fov > 0.05 && fov < 3.0))
        fov = 0.6;

    box_t extents{};
    bool haveExtents = false;
    value_t extentsValue{};
    if (connection.get("view.extents", extentsValue) && extentsValue.type == box_type) {
        extents = extentsValue.storage.box;
        haveExtents = extents.max_x > extents.min_x && extents.max_y > extents.min_y;
    }

    // ---- 换算尺度 ----
    const Vec3 toPivot = sub(pivot, camera.eye);
    const double distance = std::max(1e-6, length(toPivot));

    double screenHeight = 0.0;
    if (perspective)
        screenHeight = 2.0 * distance * std::tan(fov * 0.5);
    else if (haveExtents)
        screenHeight = extents.max_y - extents.min_y;
    else
        screenHeight = std::max(1.0, distance);
    if (!std::isfinite(screenHeight) || screenHeight <= 0.0)
        screenHeight = std::max(1.0, distance);

    // ---- 平移（设备 X / Z）----
    double moveRight = axis[0];
    double moveUp    = axis[2];
    double moveDepth = axis[1];
    if (tune.swapDepthUp)
        std::swap(moveUp, moveDepth);

    Vec3 delta{};
    delta = add(delta, scale(camera.right, moveRight * tune.panPerSecond * dt * screenHeight));
    delta = add(delta, scale(camera.up,    moveUp * tune.panPerSecond * dt * screenHeight));

    // ---- 推拉（设备 Y）----
    Vec3 dolly{};
    double extentsFactor = 1.0;
    if (perspective)
        dolly = scale(camera.back, -moveDepth * tune.zoomPerSecond * dt * distance);
    else
        extentsFactor = std::exp(-moveDepth * tune.zoomPerSecond * dt);

    // ---- 旋转（设备 Rx / Ry / Rz）----
    if (rotatable) {
        // 设备轴和「相机要绕哪根轴转」不是一一对应的：
        //   Rx（前后倾）→ 绕相机 X 转
        //   Ry / Rz     → 绕视线滚转 / 绕相机 Y 转，但两根线是互换的
        const double rollSource = tune.swapRollYaw ? axis[5] : axis[4];
        const double yawSource  = tune.swapRollYaw ? axis[4] : axis[5];
        const double pitch = axis[3] * tune.rotationPerSecond * dt;
        const double roll  = rollSource * tune.rotationPerSecond * dt;
        const double yaw   = yawSource * tune.rotationPerSecond * dt;

        double rotation[9] = {};
        rotationMatrix(pitch, yaw, roll, rotation);

        const Vec3 offset = sub(camera.eye, pivot);
        const Camera basis = camera;
        camera.right = normalized(rotateInBasis(basis.right, basis, rotation));
        camera.up    = normalized(rotateInBasis(basis.up, basis, rotation));
        camera.back  = normalized(rotateInBasis(basis.back, basis, rotation));
        camera.eye   = add(pivot, rotateInBasis(offset, basis, rotation));
    }

    orthonormalize(camera);

    camera.eye = add(add(camera.eye, delta), dolly);

    // 透视投影下把距离夹住：太近会穿进模型（画面炸成长三角），太远整块被裁掉
    if (perspective && connection.motionStartDistance > 1e-6) {
        const Vec3 offset = sub(camera.eye, pivot);
        const double distanceNow = length(offset);
        if (distanceNow > 1e-9) {
            const double low  = connection.motionStartDistance * 0.10;
            const double high = connection.motionStartDistance * 1.80;
            if (distanceNow < low || distanceNow > high) {
                const double target = std::clamp(distanceNow, low, high);
                camera.eye = add(pivot, scale(offset, target / distanceNow));
            }
        }
    }

    if (!sane(camera))
        return;

    // ---- 写回 ----
    if (!connection.moving) {
        connection.moving = true;
        connection.motionStartDistance = distance;
        writeBool(connection, "motion", true);
        logFormat("运动开始（%s）：标志=0x%X 透视=%d 可旋转=%d 有枢轴=%d 有 extents=%d 距离=%.1f",
                  connection.appName.c_str(), state.flags, perspective ? 1 : 0,
                  rotatable ? 1 : 0, havePivot ? 1 : 0, haveExtents ? 1 : 0, distance);
    }

    writeLong(connection, "transaction", 1);

    // 枢轴只在运动结束时写一次（见 endMotion）
    if (havePivot && (std::fabs(delta.x) + std::fabs(delta.y) + std::fabs(delta.z)) > 1e-9) {
        const Vec3 target = add(pivot, delta);
        connection.pendingPivot[0] = target.x;
        connection.pendingPivot[1] = target.y;
        connection.pendingPivot[2] = target.z;
        connection.hasPendingPivot = true;
    }

    const long cameraResult = writeMatrix(connection, "view.affine", camera);

    long extentsResult = 0;
    if (!perspective && haveExtents && std::fabs(extentsFactor - 1.0) > 1e-9) {
        box_t scaled = extents;
        scaled.min_x *= extentsFactor;
        scaled.max_x *= extentsFactor;
        scaled.min_y *= extentsFactor;
        scaled.max_y *= extentsFactor;
        extentsResult = writeBox(connection, "view.extents", scaled);

        if (!connection.extentsLogged) {
            connection.extentsLogged = true;
            logFormat("正交缩放：宽 %.3f -> %.3f（系数 %.4f）",
                      extents.max_x - extents.min_x, scaled.max_x - scaled.min_x, extentsFactor);
        }
    }

    writeLong(connection, "transaction", 0);

    // 每 200 ms 打一行，看看到底是没写进去、还是写进去了没刷新
    static unsigned long long lastDiagMs = 0;
    if (now - lastDiagMs >= 200) {
        lastDiagMs = now;
        logTrace("帧：轴(%.2f %.2f %.2f | %.2f %.2f %.2f) 眼(%.1f %.1f %.1f) 枢(%.1f %.1f %.1f) 距离=%.1f 剪切 读%.4f 写%.4f 相机rc=0x%lX",
                  axis[0], axis[1], axis[2], axis[3], axis[4], axis[5],
                  camera.eye.x, camera.eye.y, camera.eye.z,
                  pivot.x, pivot.y, pivot.z,
                  length(sub(camera.eye, pivot)), readSkew, dot(camera.up, camera.back),
                  static_cast<unsigned long>(cameraResult));
    }

    if ((cameraResult || extentsResult) && !connection.setFailureLogged) {
        connection.setFailureLogged = true;
        logFormat("应用拒绝了更新：相机 0x%lX，范围 0x%lX",
                  static_cast<unsigned long>(cameraResult),
                  static_cast<unsigned long>(extentsResult));
    }

    logTrace("轴 %.2f %.2f %.2f %.2f %.2f %.2f 眼(%.2f %.2f %.2f)",
             axis[0], axis[1], axis[2], axis[3], axis[4], axis[5],
             camera.eye.x, camera.eye.y, camera.eye.z);
}

}  // namespace orbi::navlib
