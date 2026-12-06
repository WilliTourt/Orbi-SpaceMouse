// ===========================================================================
//  orbi :: exodrive
//
//  从共享内存 Local\OrbiRuntime 读 6 轴数据，从「外部」驱动正在运行的
//  SolidWorks 视图。不写插件、不注入、不进 SolidWorks 进程，全程 IDispatch
//  后期绑定（按 DISPID 调 Invoke）。
//
//  几条硬规矩：
//    * 只连已经在跑的那个 SolidWorks 实例（GetActiveObject）。SW 没开时
//      绝不 CoCreateInstance 把它整只拉起来。
//    * 主线程是 STA，所有 COM 调用只发生在主线程上；看门狗线程只读时间戳，
//      不碰任何 COM 指针（跨套间直接用 IDispatch 是错的）。
//    * 控制台输出全部是 ASCII，中文只出现在注释里 —— 这样不管控制台代码页
//      是 936 还是 65001 都不会乱码。
//    * 只依赖 Win32 + COM + CRT，不用 ATL/MFC，所以自带一个极简 ComPtr。
// ===========================================================================

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "user32.lib")

// windows.h 里的 min/max 宏会撕了 std::clamp / std::max，先把它们关掉
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <mmsystem.h>   // timeBeginPeriod / timeEndPeriod
#include <objbase.h>
#include <oaidl.h>      // VARIANT / DISPPARAMS / IDispatch
#include <oleauto.h>    // GetActiveObject / SysFreeString

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

namespace orbi::exodrive {

// ---------------------------------------------------------------------------
//  常量
// ---------------------------------------------------------------------------

// 共享内存：名字、映射长度、头部校验值
constexpr wchar_t kMappingName[] = L"Local\\OrbiRuntime";
constexpr SIZE_T  kMappingBytes  = 116;

constexpr uint32_t kStateMagic     = 0x4F524249u;  // 'ORBI'
constexpr uint32_t kStateVersion   = 1u;
constexpr uint32_t kFlagConnected  = 1u << 0;      // flags bit0 = 设备已连接

// 增量增益。手感不对就改这几个数：都是「每帧」增量，60Hz 下乘以 60 就是一秒。
// 下面是「速度」，不是「每帧增量」：
// 每帧的实际增量 = 速度 × 这一帧真正过去了多久。
// 这样 SW 忙着画图、帧被拖长的时候，转角会自己补上，速度始终一致，
// 视觉上才不一顿一顿。数值按原来 60Hz 下的手感折算。
constexpr double kRotSpeed  = 3.0;    // 满推时每秒转 3.0 弧度
constexpr double kPanSpeed  = 0.12;   // 满推时每秒平移 0.12 米
constexpr double kZoomRate  = 3.0;    // 满推时每秒让缩放倍率变化 3.0
constexpr double kZoomMin  = 0.2;    // ZoomByFactor 结果的夹紧下限
constexpr double kZoomMax  = 5.0;    // ZoomByFactor 结果的夹紧上限

// 时间参数（毫秒，除 kFramePeriodUs）
// 目标 50Hz，不是 60。
// 一次跨进程调用 + SW 重绘实测要 13~17ms，60Hz 只有 16.7ms 预算，
// 一忙就积压，表现出来反而是一顿一顿。留出余量比刷数字重要。
constexpr int64_t kFramePeriodUs      = 20000;
constexpr int64_t kMappingRetryMs     = 500;     // 共享内存打不开时的重试间隔
constexpr int64_t kAttachRetryMs      = 500;     // 连不上 SW 时的重试间隔
constexpr int64_t kHangTimeoutMs      = 3000;    // 超过这么久没成功调用就判定无响应
constexpr int64_t kHungProbeMs        = 1000;    // 暂停驱动期间的试探间隔
constexpr int64_t kDocLabelRefreshMs  = 1000;    // 文档名的刷新间隔
constexpr int64_t kAttachLogRepeatMs  = 10000;   // 连不上时同一条原因的重复打印间隔
constexpr int64_t kStatusPeriodMs     = 1000;    // 状态行周期
constexpr int64_t kWatchdogTickMs     = 50;      // 看门狗巡检周期
constexpr int64_t kStaleHeaderMs      = 3000;    // 头部一直不对就重开映射

// SolidWorks 标识
constexpr wchar_t kSwClsid[]  = L"{666AAEE2-7A21-40FC-B768-2078840A88C3}";
constexpr wchar_t kSwProgId[] = L"SldWorks.Application";

// 已在本机验证过的 DISPID（别乱改，改之前先用 tlb 对一遍）
constexpr DISPID kDispIdActiveDoc         = 0x01;     // ISldWorks::ActiveDoc      属性取
constexpr DISPID kDispIdActiveView        = 0x10002;  // IModelDoc2::ActiveView    属性取
constexpr DISPID kDispIdZoomByFactor      = 0x18;     // IModelView::ZoomByFactor  (double, double)
constexpr DISPID kDispIdTranslateBy       = 0x19;     // IModelView::TranslateBy   (double, double) 单位米
constexpr DISPID kDispIdRotateAboutCenter = 0x1A;     // IModelView::RotateAboutCenter(double, double)
constexpr DISPID kDispIdRollBy            = 0x46;     // IModelView::RollBy        (double)

// 几个常见 HRESULT。写死数值是为了不依赖某些 SDK 里可能缺的宏。
constexpr uint32_t kHrMkEUnavailable  = 0x800401E3u;  // MK_E_UNAVAILABLE：ROT 里没有该类的活动实例
constexpr uint32_t kHrRpcDisconnected = 0x80010108u;  // RPC_E_DISCONNECTED：对象所在进程没了
constexpr uint32_t kHrObjNotConnected = 0x800401FDu;  // CO_E_OBJNOTCONNECTED

constexpr bool hrIs(HRESULT hr, uint32_t code) noexcept
{
    return static_cast<uint32_t>(hr) == code;
}

// ---------------------------------------------------------------------------
//  共享内存里的那份状态（116 字节，pack 8）
// ---------------------------------------------------------------------------
#pragma pack(push, 8)
struct OrbiState
{
    uint32_t magic   = 0;
    uint32_t version = 0;
    uint32_t seq     = 0;
    uint32_t flags   = 0;        // bit0 = 设备已连接
    float    axis[6] = {};       // X Y Z Rx Ry Rz，归一化 -1..1
    uint32_t buttons = 0;
    float    period  = 0.0f;     // 秒
    uint32_t rateHz  = 0;
    char     deviceName[64] = {};
};
#pragma pack(pop)

static_assert(sizeof(OrbiState) == kMappingBytes, "OrbiState layout drifted from the 116-byte contract");
static_assert(offsetof(OrbiState, axis) == 16, "OrbiState.axis must start at byte 16");
static_assert(offsetof(OrbiState, buttons) == 40, "OrbiState.buttons must start at byte 40");
static_assert(offsetof(OrbiState, deviceName) == 52, "OrbiState.deviceName must start at byte 52");

// ---------------------------------------------------------------------------
//  全局状态（主线程 + 看门狗线程共享，只放原子量和锁）
// ---------------------------------------------------------------------------
std::mutex           g_logMutex;
std::atomic<bool>    g_stop{false};
std::atomic<bool>    g_hung{false};            // 当前是否判定 SW 无响应
std::atomic<bool>    g_hangAnnounced{false};   // 「暂停驱动」这句话是否已经说过
std::atomic<int64_t> g_lastSuccessMs{0};       // 上一次 Invoke 正常返回的时刻
std::atomic<int64_t> g_inflightStartMs{0};     // 当前这帧 API 调用的开始时刻，0 = 不在调用中

// ---------------------------------------------------------------------------
//  基础工具
// ---------------------------------------------------------------------------
int64_t nowMs() noexcept
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// 控制台输出统一走这里：加锁 + 立刻 flush，主线程和看门狗线程都能安全调用
void logLine(const char* fmt, ...)
{
    char buffer[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buffer, sizeof buffer, fmt, ap);
    va_end(ap);

    std::lock_guard<std::mutex> guard(g_logMutex);
    std::fputs(buffer, stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

std::string wideToUtf8(const wchar_t* w, int len = -1)
{
    if (w == nullptr) {
        return {};
    }
    const int need = WideCharToMultiByte(CP_UTF8, 0, w, len, nullptr, 0, nullptr, nullptr);
    if (need <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, len, out.data(), need, nullptr, nullptr);
    return out;
}

// HRESULT -> "0x800401E3 (description)"，看不懂的错就只留数值
std::string hrText(HRESULT hr)
{
    char code[24];
    std::snprintf(code, sizeof code, "0x%08lX", static_cast<unsigned long>(hr));

    std::string out = code;

    LPWSTR message = nullptr;
    const DWORD chars = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        static_cast<DWORD>(hr),
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&message),
        0,
        nullptr);

    if (chars != 0 && message != nullptr) {
        std::wstring text(message, chars);
        while (!text.empty()) {
            const wchar_t tail = text.back();
            if (tail == L'\r' || tail == L'\n' || tail == L' ' || tail == L'.') {
                text.pop_back();
            } else {
                break;
            }
        }
        if (!text.empty()) {
            out += " (";
            out += wideToUtf8(text.c_str(), static_cast<int>(text.size()));
            out += ")";
        }
    }
    if (message != nullptr) {
        LocalFree(message);
    }
    return out;
}

std::string win32Text(DWORD error)
{
    return hrText(HRESULT_FROM_WIN32(error));
}

// ---------------------------------------------------------------------------
//  极简 ComPtr（不引 ATL）
// ---------------------------------------------------------------------------
template <typename T>
class ComPtr
{
public:
    ComPtr() noexcept = default;
    ~ComPtr() { reset(); }

    ComPtr(const ComPtr&)            = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }

    ComPtr& operator=(ComPtr&& other) noexcept
    {
        if (this != &other) {
            reset();
            ptr_       = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }

    void reset() noexcept
    {
        if (ptr_ != nullptr) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

    // 接管一个已经拿到手的引用（AddRef 由调用方负责）
    void attach(T* raw) noexcept
    {
        reset();
        ptr_ = raw;
    }

    // 给 QueryInterface / 出参用的地址
    T** put() noexcept
    {
        reset();
        return &ptr_;
    }

    T* get() const noexcept { return ptr_; }
    T* operator->() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    T* ptr_ = nullptr;
};

// ---------------------------------------------------------------------------
//  共享内存读者
// ---------------------------------------------------------------------------
class SharedMemoryReader
{
public:
    SharedMemoryReader() = default;
    ~SharedMemoryReader() { close(); }

    SharedMemoryReader(const SharedMemoryReader&)            = delete;
    SharedMemoryReader& operator=(const SharedMemoryReader&) = delete;

    // 没映射上就每 kMappingRetryMs 试一次（生产方 OrbiStudio 可能后启动）
    bool poll(int64_t now);

    bool mapped() const noexcept { return view_ != nullptr; }

    void close() noexcept;

    // 带 seq 双读的快照：生产方写一半时不会拿到撕裂的数据
    OrbiState read() const;

private:
    HANDLE     mapping_        = nullptr;
    OrbiState* view_           = nullptr;
    int64_t    nextAttemptMs_  = 0;
    bool       reportedMissing_ = false;
};

void SharedMemoryReader::close() noexcept
{
    if (view_ != nullptr) {
        UnmapViewOfFile(view_);
        view_ = nullptr;
    }
    if (mapping_ != nullptr) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
    }
    nextAttemptMs_  = 0;
}

bool SharedMemoryReader::poll(int64_t now)
{
    if (view_ != nullptr) {
        return true;
    }
    if (now < nextAttemptMs_) {
        return false;
    }
    nextAttemptMs_ = now + kMappingRetryMs;

    HANDLE handle = OpenFileMappingW(FILE_MAP_READ, FALSE, kMappingName);
    if (handle == nullptr) {
        const DWORD error = GetLastError();
        if (!reportedMissing_) {
            reportedMissing_ = true;
            logLine("shared memory \"Local\\OrbiRuntime\" is not there yet (%s); "
                    "retrying every %lld ms -- start OrbiStudio if it is not running",
                    win32Text(error).c_str(),
                    static_cast<long long>(kMappingRetryMs));
        }
        return false;
    }

    void* view = MapViewOfFile(handle, FILE_MAP_READ, 0, 0, kMappingBytes);
    if (view == nullptr) {
        const DWORD error = GetLastError();
        logLine("MapViewOfFile(%llu bytes) failed: %s -- retrying every %lld ms",
                static_cast<unsigned long long>(kMappingBytes),
                win32Text(error).c_str(),
                static_cast<long long>(kMappingRetryMs));
        CloseHandle(handle);
        return false;
    }

    mapping_         = handle;
    view_            = static_cast<OrbiState*>(view);
    reportedMissing_ = false;

    logLine("attached to shared memory \"Local\\OrbiRuntime\": %llu bytes mapped read-only",
            static_cast<unsigned long long>(kMappingBytes));
    return true;
}

OrbiState SharedMemoryReader::read() const
{
    OrbiState snapshot{};
    if (view_ == nullptr) {
        return snapshot;
    }

    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t seqBefore = view_->seq;
        std::memcpy(&snapshot, view_, sizeof snapshot);
        const uint32_t seqAfter = view_->seq;
        if (seqBefore == seqAfter) {
            break;
        }
    }
    return snapshot;
}

// ---------------------------------------------------------------------------
//  IDispatch 调用层
// ---------------------------------------------------------------------------

// 调用失败按 (成员, HRESULT) 节流：同一类错误 5 秒最多喊一次，避免刷屏
struct FailureSlot
{
    const char* what   = nullptr;
    HRESULT     hr     = S_OK;
    int64_t     lastMs = 0;
};

FailureSlot g_failureSlots[8];

void releaseExcepInfo(EXCEPINFO& info) noexcept
{
    if (info.bstrSource != nullptr) {
        SysFreeString(info.bstrSource);
    }
    if (info.bstrDescription != nullptr) {
        SysFreeString(info.bstrDescription);
    }
    if (info.bstrHelpFile != nullptr) {
        SysFreeString(info.bstrHelpFile);
    }
    std::memset(&info, 0, sizeof info);
}

void reportApiFailure(const char* what, HRESULT hr, const EXCEPINFO* info, UINT argError)
{
    const int64_t now = nowMs();

    bool shouldPrint = true;
    FailureSlot* empty = nullptr;
    for (FailureSlot& slot : g_failureSlots) {
        if (slot.what == what && slot.hr == hr) {
            shouldPrint = (now - slot.lastMs) >= 5000;
            slot.lastMs = now;
            break;
        }
        if (slot.what == nullptr && empty == nullptr) {
            empty = &slot;
        }
    }
    if (!shouldPrint) {
        return;
    }
    if (empty != nullptr) {
        empty->what   = what;
        empty->hr     = hr;
        empty->lastMs = now;
    }

    std::string detail = hrText(hr);
    if (info != nullptr && info->bstrDescription != nullptr && info->bstrDescription[0] != L'\0') {
        detail += " [";
        detail += wideToUtf8(info->bstrDescription, static_cast<int>(SysStringLen(info->bstrDescription)));
        detail += "]";
    }
    if (argError != 0) {
        detail += " (bad argument index)";
    }
    logLine("API call %s failed: %s", what, detail.c_str());
}

// 属性取：0 个参数，结果放 *out
HRESULT invokeGetProperty(IDispatch* target, DISPID id, VARIANT* out, const char* what)
{
    VariantInit(out);

    DISPPARAMS params{};
    params.rgvarg            = nullptr;
    params.rgdispidNamedArgs = nullptr;
    params.cArgs             = 0;
    params.cNamedArgs        = 0;

    EXCEPINFO info{};
    UINT argError = 0;
    const HRESULT hr = target->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET,
                                      &params, out, &info, &argError);
    if (FAILED(hr)) {
        reportApiFailure(what, hr, &info, argError);
    }
    releaseExcepInfo(info);
    return hr;
}

// 方法调用。values[] 按「形参顺序」给，函数内部按 COM Automation 规则倒序塞进 rgvarg
HRESULT invokeMethodN(IDispatch* target, DISPID id, const double* values, size_t count, const char* what)
{
    if (target == nullptr || count == 0 || count > 2) {
        return E_INVALIDARG;
    }

    VARIANT args[2];
    for (size_t i = 0; i < count; ++i) {
        VariantInit(&args[i]);
        args[i].vt = VT_R8;
        // 关键：rgvarg 是倒序的 —— rgvarg[0] 对应形参表里的最后一个形参。
        // 所以两参数方法先把第二个参数放进去，再放第一个。
        args[i].dblVal = values[count - 1 - i];
    }

    DISPPARAMS params{};
    params.rgvarg            = args;
    params.rgdispidNamedArgs = nullptr;                       // 全是位置参数
    params.cArgs             = static_cast<UINT>(count);
    params.cNamedArgs        = 0;

    EXCEPINFO info{};
    UINT argError = 0;
    const HRESULT hr = target->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD,
                                      &params, nullptr, &info, &argError);
    if (FAILED(hr)) {
        reportApiFailure(what, hr, &info, argError);
    }
    releaseExcepInfo(info);

    for (size_t i = 0; i < count; ++i) {
        VariantClear(&args[i]);
    }
    return hr;
}

HRESULT invokeMethod1(IDispatch* target, DISPID id, double a, const char* what)
{
    return invokeMethodN(target, id, &a, 1, what);
}

HRESULT invokeMethod2(IDispatch* target, DISPID id, double first, double second, const char* what)
{
    const double values[2] = {first, second};
    return invokeMethodN(target, id, values, 2, what);
}

// 从 VARIANT 里取 IDispatch*（ActiveDoc / ActiveView 都走这里）
ComPtr<IDispatch> takeDispatch(VARIANT* value, const char* what)
{
    ComPtr<IDispatch> result;

    switch (V_VT(value)) {
    case VT_DISPATCH: {
        IDispatch* raw = V_DISPATCH(value);
        if (raw != nullptr) {
            raw->AddRef();          // VariantClear 会 Release，所以先自己加一次
            result.attach(raw);
        }
        // raw == nullptr：没有活动文档，正常情况
        break;
    }
    case VT_UNKNOWN: {
        IUnknown* raw = V_UNKNOWN(value);
        if (raw != nullptr) {
            IDispatch* asDispatch = nullptr;
            const HRESULT hr = raw->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&asDispatch));
            if (SUCCEEDED(hr)) {
                result.attach(asDispatch);
            } else {
                logLine("%s returned VT_UNKNOWN and QueryInterface(IID_IDispatch) failed: %s",
                        what, hrText(hr).c_str());
            }
        }
        break;
    }
    case VT_EMPTY:
    case VT_NULL:
        break;                      // 空 = 没有活动文档
    default:
        logLine("%s returned an unexpected variant type %u (expected VT_DISPATCH)",
                what, static_cast<unsigned>(V_VT(value)));
        break;
    }
    return result;
}

// ---------------------------------------------------------------------------
//  SolidWorks 驱动
// ---------------------------------------------------------------------------

// 轴值整形：挡 NaN/Inf，超范围就夹到 -1..1。坏数据不应该把视图甩飞。
double axisValue(float raw) noexcept
{
    const double value = static_cast<double>(raw);
    if (!std::isfinite(value)) {
        return 0.0;
    }
    return std::clamp(value, -1.0, 1.0);
}

struct FrameOutcome
{
    bool   responded    = false;   // 本帧 Invoke 有返回，说明 STA 还活着
    bool   docPresent   = false;
    bool   viewPresent  = false;
    bool   drove        = false;   // 本帧真的下发过运动调用
    double apiMs        = 0.0;     // 本帧所有 Invoke 的总耗时
};

class SwDriver
{
public:
    bool ensureAttached(int64_t now);
    void drop(const char* reason);

    bool attached() const noexcept { return sw_.get() != nullptr; }
    const std::string& docLabel() const noexcept { return docLabel_; }

    FrameOutcome runFrame(const OrbiState& state, bool allowDrive, bool refreshDocLabel, int64_t now);
    void releaseAll() noexcept;

private:
    bool attach();
    void reportAttachFailure(const std::string& why, int64_t now);
    std::string queryDocLabel(IDispatch* doc);

    ComPtr<IDispatch> sw_;      // ISldWorks
    ComPtr<IDispatch> doc_;     // IModelDoc2（缓存，过期才重取）
    ComPtr<IDispatch> view_;    // IModelView（缓存，过期才重取）
    int64_t           viewRefreshedAt_ = 0;   // doc_/view_ 上次刷新的时刻（ms）
    int64_t           lastFrameMs_     = 0;   // 上一帧时刻，用来算真实帧间隔

    DISPID      pathNameDispId_    = DISPID_UNKNOWN;
    bool        pathNameProbed_    = false;
    int64_t     nextAttachMs_      = 0;
    int64_t     lastAttachLogMs_   = 0;
    std::string lastAttachWhy_;
    std::string docLabel_          = "(none)";
};

bool SwDriver::ensureAttached(int64_t now)
{
    if (sw_.get() != nullptr) {
        return true;
    }
    if (now < nextAttachMs_) {
        return false;
    }
    nextAttachMs_ = now + kAttachRetryMs;
    return attach();
}

bool SwDriver::attach()
{
    CLSID clsid{};
    HRESULT hr = CLSIDFromString(kSwClsid, &clsid);
    if (FAILED(hr)) {
        // 理论上不会走到这里；CLSID 解析不了就用 ProgID 兜一次
        hr = CLSIDFromProgID(kSwProgId, &clsid);
        if (FAILED(hr)) {
            reportAttachFailure("cannot resolve the SolidWorks CLSID/ProgID (" + hrText(hr) +
                                    "); is SolidWorks installed?",
                                nowMs());
            return false;
        }
    }

    // 只连已经在跑的那一个。SW 没开就会返回 MK_E_UNAVAILABLE —— 我们不负责启动它。
    IUnknown* unknown = nullptr;
    hr = GetActiveObject(clsid, nullptr, &unknown);
    if (FAILED(hr) || unknown == nullptr) {
        std::string why;
        if (hrIs(hr, kHrMkEUnavailable)) {
            why = "no running SolidWorks instance is registered (GetActiveObject -> MK_E_UNAVAILABLE); "
                  "open SolidWorks yourself first -- this tool never launches it";
        } else {
            why = "GetActiveObject failed: " + hrText(hr);
        }
        if (unknown != nullptr) {
            unknown->Release();
        }
        reportAttachFailure(why, nowMs());
        return false;
    }

    ComPtr<IDispatch> dispatch;
    hr = unknown->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(dispatch.put()));
    unknown->Release();
    if (FAILED(hr)) {
        reportAttachFailure("SolidWorks QueryInterface(IID_IDispatch) failed: " + hrText(hr), nowMs());
        return false;
    }

    sw_ = std::move(dispatch);
    pathNameDispId_ = DISPID_UNKNOWN;
    pathNameProbed_ = false;
    docLabel_       = "(none)";
    nextAttachMs_   = 0;
    lastAttachLogMs_ = 0;
    lastAttachWhy_.clear();

    g_lastSuccessMs.store(nowMs(), std::memory_order_relaxed);

    logLine("attached to the RUNNING SolidWorks instance via GetActiveObject (nothing was launched)");
    return true;
}

void SwDriver::reportAttachFailure(const std::string& why, int64_t now)
{
    // 同一条原因 10 秒才再喊一次，换了原因立刻喊
    if (why != lastAttachWhy_ || lastAttachLogMs_ == 0 || (now - lastAttachLogMs_) >= kAttachLogRepeatMs) {
        lastAttachWhy_   = why;
        lastAttachLogMs_ = now;
        logLine("SolidWorks link: %s", why.c_str());
    }
}

void SwDriver::drop(const char* reason)
{
    if (sw_.get() == nullptr) {
        return;
    }
    logLine("dropping the SolidWorks link: %s", reason);

    view_.reset();
    doc_.reset();
    sw_.reset();

    docLabel_        = "(none)";
    pathNameDispId_  = DISPID_UNKNOWN;
    pathNameProbed_  = false;
    nextAttachMs_    = 0;
    lastAttachLogMs_ = 0;
    lastAttachWhy_.clear();
}

void SwDriver::releaseAll() noexcept
{
    view_.reset();
    doc_.reset();
    sw_.reset();
}

std::string SwDriver::queryDocLabel(IDispatch* doc)
{
    if (doc == nullptr) {
        return "(none)";
    }

    // GetPathName 不在固定 DISPID 表里，用 GetIDsOfNames 现查一次就缓存下来
    if (!pathNameProbed_) {
        pathNameProbed_ = true;
        OLECHAR nameBuffer[] = L"GetPathName";
        LPOLESTR names[1] = {nameBuffer};
        DISPID id = DISPID_UNKNOWN;
        const HRESULT hr = doc->GetIDsOfNames(IID_NULL, names, 1, LOCALE_USER_DEFAULT, &id);
        if (SUCCEEDED(hr)) {
            pathNameDispId_ = id;
        } else {
            logLine("GetIDsOfNames(\"GetPathName\") failed: %s -- the status line will show doc=<object>",
                    hrText(hr).c_str());
        }
    }

    if (pathNameDispId_ == DISPID_UNKNOWN) {
        return "<object>";
    }

    VARIANT value;
    VariantInit(&value);

    DISPPARAMS params{};
    params.rgvarg            = nullptr;
    params.rgdispidNamedArgs = nullptr;
    params.cArgs             = 0;
    params.cNamedArgs        = 0;

    EXCEPINFO info{};
    UINT argError = 0;
    const HRESULT hr = doc->Invoke(pathNameDispId_, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET,
                                   &params, &value, &info, &argError);
    if (FAILED(hr)) {
        reportApiFailure("IModelDoc2::GetPathName", hr, &info, argError);
    }
    releaseExcepInfo(info);

    std::string label = "<unnamed>";
    if (SUCCEEDED(hr) && V_VT(&value) == VT_BSTR && V_BSTR(&value) != nullptr) {
        const std::string path = wideToUtf8(V_BSTR(&value), static_cast<int>(SysStringLen(V_BSTR(&value))));
        if (!path.empty()) {
            const size_t slash = path.find_last_of("\\/");
            label = (slash == std::string::npos) ? path : path.substr(slash + 1);
        }
    }
    VariantClear(&value);
    return label;
}

FrameOutcome SwDriver::runFrame(const OrbiState& state, bool allowDrive, bool refreshDocLabel, int64_t now)
{
    FrameOutcome outcome;
    if (sw_.get() == nullptr) {
        return outcome;
    }

    const auto frameStart = std::chrono::steady_clock::now();

    // 真实帧间隔：驱动量按它积分，快帧慢帧转过的总量一致
    double dtSec = (lastFrameMs_ > 0 && now > lastFrameMs_)
                       ? double(now - lastFrameMs_) / 1000.0
                       : 1.0 / 50.0;
    if (dtSec < 0.001)
        dtSec = 0.001;
    if (dtSec > 0.100)
        dtSec = 0.100;
    lastFrameMs_ = now;

    // 告诉看门狗：从这一秒开始主线程在调 COM 了，要是长期不返回就是挂住了
    g_inflightStartMs.store(now, std::memory_order_relaxed);

    struct InflightReset
    {
        ~InflightReset() { g_inflightStartMs.store(0, std::memory_order_relaxed); }
    } inflightReset;

    struct ApiTimer
    {
        std::chrono::steady_clock::time_point start;
        FrameOutcome* outcome;
        ~ApiTimer()
        {
            outcome->apiMs = std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - start)
                                 .count();
        }
    } apiTimer{frameStart, &outcome};

    // ---- ActiveDoc / ActiveView ----
    // 每帧都重新取是两次跨进程往返，实测约 20 ms —— 比真正驱动视图还贵。
    // 文档/视图切换是低频事件，所以缓存一小段时间；过期或拿不到时再刷新。
    constexpr int64_t kViewCacheMs = 400;

    if (view_.get() == nullptr || viewRefreshedAt_ <= 0 || now - viewRefreshedAt_ > kViewCacheMs) {
    doc_.reset();
    view_.reset();

    VARIANT docValue;
    VariantInit(&docValue);
    HRESULT hr = invokeGetProperty(sw_.get(), kDispIdActiveDoc, &docValue, "ISldWorks::ActiveDoc");
    outcome.responded = true;   // 能返回就说明没卡死

    if (hrIs(hr, kHrRpcDisconnected) || hrIs(hr, kHrObjNotConnected)) {
        VariantClear(&docValue);
        drop("the SolidWorks process looks gone (ActiveDoc returned a disconnected RPC error)");
        return outcome;
    }
    if (SUCCEEDED(hr)) {
        doc_ = takeDispatch(&docValue, "ISldWorks::ActiveDoc");
    }
    VariantClear(&docValue);

    if (doc_.get() == nullptr) {
        // 没有文档不是错误：跳过驱动，状态行显示 doc=(none)
        docLabel_ = "(none)";
        return outcome;
    }
    outcome.docPresent = true;

    if (refreshDocLabel) {
        docLabel_ = queryDocLabel(doc_.get());
    }

    VARIANT viewValue;
    VariantInit(&viewValue);
    hr = invokeGetProperty(doc_.get(), kDispIdActiveView, &viewValue, "IModelDoc2::ActiveView");
    if (hrIs(hr, kHrRpcDisconnected) || hrIs(hr, kHrObjNotConnected)) {
        VariantClear(&viewValue);
        drop("the SolidWorks process looks gone (ActiveView returned a disconnected RPC error)");
        return outcome;
    }
    if (SUCCEEDED(hr)) {
        view_ = takeDispatch(&viewValue, "IModelDoc2::ActiveView");
    }
    VariantClear(&viewValue);

    if (view_.get() == nullptr) {
        viewRefreshedAt_ = now;          // 记下刷新时刻，别每帧都去问一遍
        return outcome;   // 视图还没建好（比如文档刚打开），跳过
    }
    outcome.viewPresent = true;
    viewRefreshedAt_ = now;
    }   // 缓存刷新块结束

    if (!allowDrive) {
        return outcome;
    }

    // ---- 真正下发运动 ----
    // 轴值先夹到 -1..1 并挡掉 NaN，坏数据不应该把视图甩飞
    const double x  = axisValue(state.axis[0]);
    const double y  = axisValue(state.axis[1]);
    const double z  = axisValue(state.axis[2]);
    const double rx = axisValue(state.axis[3]);
    const double ry = axisValue(state.axis[4]);
    const double rz = axisValue(state.axis[5]);

    // 这一帧应该走多远：速度 × 真实帧间隔
    const double rotStep  = kRotSpeed * dtSec;
    const double panStep  = kPanSpeed * dtSec;
    const double zoomStep = kZoomRate * dtSec;

    bool drove = false;

    // Rx / Ry -> RotateAboutCenter，方向取反（摇杆往右推应该看到模型往右转）
    if (rx != 0.0 || ry != 0.0) {
        invokeMethod2(view_.get(), kDispIdRotateAboutCenter,
                      -rx * rotStep, -ry * rotStep,
                      "IModelView::RotateAboutCenter");
        drove = true;
    }

    // Rz -> RollBy（单参数）
    if (rz != 0.0) {
        invokeMethod1(view_.get(), kDispIdRollBy, -rz * rotStep, "IModelView::RollBy");
        drove = true;
    }

    // X / Y -> TranslateBy，单位米
    if (x != 0.0 || y != 0.0) {
        invokeMethod2(view_.get(), kDispIdTranslateBy,
                      x * panStep, y * panStep,
                      "IModelView::TranslateBy");
        drove = true;
    }

    // Z -> ZoomByFactor，系数夹在 [0.2, 5.0]
    if (z != 0.0) {
        const double factor = std::clamp(1.0 - z * zoomStep, kZoomMin, kZoomMax);
        invokeMethod1(view_.get(), kDispIdZoomByFactor, factor, "IModelView::ZoomByFactor");
        drove = true;
    }

    outcome.drove = drove;
    return outcome;
}

// ---------------------------------------------------------------------------
//  状态行
// ---------------------------------------------------------------------------
// 0.12 -> ".12"，-0.03 -> "-.03"，跟示例输出对齐
void appendAxis(char* out, size_t capacity, const char* name, double value)
{
    char raw[32];
    std::snprintf(raw, sizeof raw, "%.2f", value);

    const char* body = raw;
    char sign[2] = {'\0', '\0'};
    if (*body == '-') {
        sign[0] = '-';
        ++body;
    }
    if (body[0] == '0' && body[1] == '.') {
        ++body;
    }
    std::snprintf(out, capacity, "%s=%s%s", name, sign, body);
}

void printStatusLine(const char* mode, double hz, const OrbiState& state,
                     double apiAvgMs, double apiMaxMs, const std::string& doc)
{
    char axes[6][24];
    appendAxis(axes[0], sizeof axes[0], "x",  state.axis[0]);
    appendAxis(axes[1], sizeof axes[1], "y",  state.axis[1]);
    appendAxis(axes[2], sizeof axes[2], "z",  state.axis[2]);
    appendAxis(axes[3], sizeof axes[3], "rx", state.axis[3]);
    appendAxis(axes[4], sizeof axes[4], "ry", state.axis[4]);
    appendAxis(axes[5], sizeof axes[5], "rz", state.axis[5]);

    logLine("%-8s %5.1f Hz | axes %s %s %s %s %s %s | api avg %.1fms max %.1fms | doc=%.160s",
            mode, hz,
            axes[0], axes[1], axes[2], axes[3], axes[4], axes[5],
            apiAvgMs, apiMaxMs,
            doc.c_str());
}

// ---------------------------------------------------------------------------
//  看门狗
// ---------------------------------------------------------------------------
// 只说一次：「SW 无响应，暂停驱动」
void announceHang()
{
    if (!g_hangAnnounced.exchange(true, std::memory_order_relaxed)) {
        logLine("SolidWorks is not responding (an IDispatch::Invoke call has not returned for >%lld ms) -- "
                "drive paused, shared memory is still being read",
                static_cast<long long>(kHangTimeoutMs));
    }
}

// 后台线程：只盯时间戳，绝不碰 COM 指针（跨套间用 IDispatch 是另一码事）
void watchdogLoop()
{
    while (!g_stop.load(std::memory_order_relaxed)) {
        const int64_t now = nowMs();
        const int64_t inflight = g_inflightStartMs.load(std::memory_order_relaxed);
        if (inflight != 0 && (now - inflight) >= kHangTimeoutMs) {
            g_hung.store(true, std::memory_order_relaxed);
            announceHang();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(kWatchdogTickMs));
    }
}

BOOL WINAPI consoleCtrlHandler(DWORD type)
{
    switch (type) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        g_stop.store(true, std::memory_order_relaxed);
        return TRUE;
    default:
        return FALSE;
    }
}

// ---------------------------------------------------------------------------
//  主流程
// ---------------------------------------------------------------------------
int runApp()
{
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleTitleW(L"orbi exodrive");
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    logLine("orbi exodrive -- external SolidWorks view driver (no plugin, no injection)");
    logLine("  shared memory : Local\\OrbiRuntime (%llu bytes, read-only)",
            static_cast<unsigned long long>(kMappingBytes));
    logLine("  SolidWorks    : CLSID %ls via GetActiveObject, running instance only",
            kSwClsid);
    logLine("  speeds        : rot %.2f rad/s  pan %.3f m/s  zoom %.2f /s  (clamp %.1f..%.1f)",
            kRotSpeed, kPanSpeed, kZoomRate, kZoomMin, kZoomMax);
    logLine("  loop          : ~50 Hz, motion is integrated over the real frame interval");
    logLine("");

    const HRESULT comInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(comInit)) {
        logLine("CoInitializeEx(COINIT_APARTMENTTHREADED) failed: %s -- COM needs an STA here",
                hrText(comInit).c_str());
        return 1;
    }

    if (!SetConsoleCtrlHandler(consoleCtrlHandler, TRUE)) {
        logLine("warning: SetConsoleCtrlHandler failed (%s); Ctrl+C may kill the process without cleanup",
                win32Text(GetLastError()).c_str());
    }

    if (timeBeginPeriod(1) != TIMERR_NOERROR) {
        logLine("warning: timeBeginPeriod(1) failed; frame pacing will be coarser");
    }

    SharedMemoryReader shm;
    SwDriver sw;

    std::thread watchdog(watchdogLoop);

    // ---- 统计窗口 ----
    int64_t  windowStartMs = nowMs();
    uint64_t framesInWindow = 0;
    double   apiSumMs       = 0.0;
    double   apiMaxMs       = 0.0;

    // ---- 各种「变化才说」的状态 ----
    uint32_t lastFlags        = 0xFFFFFFFFu;
    bool     headerWarned     = false;
    int64_t  badHeaderSinceMs = 0;
    int64_t  lastProbeMs      = 0;
    int64_t  lastDocLabelMs   = 0;

    const auto frameInterval = std::chrono::microseconds(kFramePeriodUs);
    auto deadline = std::chrono::steady_clock::now();

    while (!g_stop.load(std::memory_order_relaxed)) {
        const int64_t now = nowMs();

        // ---- 1) 读共享内存（生产方可能后启动，没映射上就重试）----
        shm.poll(now);

        OrbiState state{};
        bool headerOk = false;
        if (shm.mapped()) {
            state = shm.read();
            headerOk = (state.magic == kStateMagic && state.version == kStateVersion);

            if (!headerOk) {
                if (badHeaderSinceMs == 0) {
                    badHeaderSinceMs = now;
                }
                if (!headerWarned) {
                    headerWarned = true;
                    logLine("shared memory header mismatch (magic=0x%08lX version=%lu, expected 0x%08lX/%lu); "
                            "waiting for the producer to finish initialising",
                            static_cast<unsigned long>(state.magic),
                            static_cast<unsigned long>(state.version),
                            static_cast<unsigned long>(kStateMagic),
                            static_cast<unsigned long>(kStateVersion));
                }
                if ((now - badHeaderSinceMs) >= kStaleHeaderMs) {
                    logLine("shared memory header is still invalid after %lld ms -- reopening the mapping",
                            static_cast<long long>(kStaleHeaderMs));
                    shm.close();
                    badHeaderSinceMs = 0;
                    headerWarned     = false;
                    state            = OrbiState{};
                }
            } else {
                badHeaderSinceMs = 0;
                headerWarned     = false;
            }
        }

        const bool deviceConnected = headerOk && ((state.flags & kFlagConnected) != 0);

        if (headerOk && state.flags != lastFlags) {
            lastFlags = state.flags;
            char deviceName[65];
            std::memcpy(deviceName, state.deviceName, sizeof state.deviceName);
            deviceName[sizeof deviceName - 1] = '\0';

            if (deviceConnected) {
                logLine("Orbi device reports CONNECTED (device=\"%.63s\", report rate %lu Hz)",
                        deviceName, static_cast<unsigned long>(state.rateHz));
            } else {
                logLine("Orbi device reports NOT connected (flags=0x%08lX) -- idling, shared memory still read",
                        static_cast<unsigned long>(state.flags));
            }
        }

        // ---- 2) 连 SolidWorks（没开就一直等，不去启动它）----
        sw.ensureAttached(now);
        const bool attached = sw.attached();

        // ---- 3) 无响应判定 ----
        // 两个来源：看门狗发现某次 Invoke 卡了 >3s；或者主循环自己发现 >3s 没有成功返回过。
        const int64_t lastSuccess = g_lastSuccessMs.load(std::memory_order_relaxed);
        const bool stalled = attached && lastSuccess != 0 && (now - lastSuccess) > kHangTimeoutMs;

        if (g_hung.load(std::memory_order_relaxed)) {
            if (!stalled) {
                g_hung.store(false, std::memory_order_relaxed);
                if (g_hangAnnounced.exchange(false, std::memory_order_relaxed)) {
                    logLine("SolidWorks is responding again -- drive resumed");
                }
            }
        } else if (stalled) {
            g_hung.store(true, std::memory_order_relaxed);
        }

        const bool hung = g_hung.load(std::memory_order_relaxed);
        if (hung) {
            announceHang();
        }

        // ---- 4) 本帧要不要碰 COM ----
        // 正常状态每帧都取一次 ActiveDoc/ActiveView。挂住的时候降到 1s 探一次，
        // 这样主循环还能继续读共享内存、继续打状态行，不至于陪着一起僵死。
        const bool callApi = attached && (!hung || (now - lastProbeMs) >= kHungProbeMs);
        const bool allowDrive = callApi && headerOk && deviceConnected && !hung;
        const bool wantDocLabel = callApi && (now - lastDocLabelMs) >= kDocLabelRefreshMs;

        FrameOutcome outcome;
        if (callApi) {
            lastProbeMs = now;
            outcome = sw.runFrame(state, allowDrive, wantDocLabel, now);
            if (outcome.responded) {
                g_lastSuccessMs.store(nowMs(), std::memory_order_relaxed);
            }
            if (wantDocLabel) {
                lastDocLabelMs = now;
            }
        }

        // ---- 5) 统计 ----
        ++framesInWindow;
        apiSumMs += outcome.apiMs;
        apiMaxMs = std::max(apiMaxMs, outcome.apiMs);

        if ((now - windowStartMs) >= kStatusPeriodMs) {
            const double seconds = static_cast<double>(now - windowStartMs) / 1000.0;
            const double hz = (seconds > 0.0) ? static_cast<double>(framesInWindow) / seconds : 0.0;
            const double apiAvgMs = (framesInWindow > 0)
                                        ? apiSumMs / static_cast<double>(framesInWindow)
                                        : 0.0;

            const char* mode = "driving";
            if (hung) {
                mode = "paused";
            } else if (!attached) {
                mode = "offline";
            } else if (!headerOk) {
                mode = "no-shm";
            } else if (!deviceConnected) {
                mode = "no-dev";
            } else if (outcome.drove) {
                mode = "driving";
            } else {
                mode = "idle";
            }

            printStatusLine(mode, hz, state, apiAvgMs, apiMaxMs, sw.docLabel());

            windowStartMs  = now;
            framesInWindow = 0;
            apiSumMs       = 0.0;
            apiMaxMs       = 0.0;
        }

        // ---- 6) 60Hz 对齐（单调时钟，不补帧）----
        deadline += frameInterval;
        const auto current = std::chrono::steady_clock::now();
        if (current < deadline) {
            std::this_thread::sleep_until(deadline);
        } else if ((current - deadline) > (frameInterval * 20)) {
            // 被一次 Invoke 拖了几百毫秒，别追帧，重新对齐就好
            deadline = current;
        }
    }

    // ---- 收尾 ----
    logLine("");
    logLine("Ctrl+C received -- shutting down");

    g_stop.store(true, std::memory_order_relaxed);
    if (watchdog.joinable()) {
        watchdog.join();
    }

    logLine("releasing the SolidWorks link and COM");
    sw.releaseAll();
    timeEndPeriod(1);
    CoUninitialize();

    logLine("exodrive stopped.");
    return 0;
}

}  // namespace orbi::exodrive

// 真正的入口。COM 的初始化和释放都在 runApp 里成对出现，退出前先把手里的
// interface 全放掉再 CoUninitialize。
int main()
{
    return orbi::exodrive::runApp();
}
