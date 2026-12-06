// ============================================================================
//  TDxInput 兼容层实现
//
//  它住在别的进程里（SolidWorks、SketchUp、Maya……），所以规矩只有一条：
//  极简、不崩、不依赖外部东西。整个 DLL 只用 Win32 + 共享内存，不链 ATL、不链 Qt。
//
//  数据来源：Local\OrbiRuntime（OrbiStudio.exe 发布）
//  服务对象：3Dconnexion 的 8 个 CoClass，接口布局见 TdxShim.h
// ============================================================================

#include "TdxShim.h"

#include <cmath>
#include <cstring>
#include <new>
#include <string>

using namespace orbi::tdx;

namespace {

// ============================================================================
//  数据源
// ============================================================================

// 布局必须与 OrbiStudio 的 OrbiSharedState 完全一致。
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

static_assert(sizeof(OrbiState) == 116, "共享内存布局必须与 OrbiStudio 一致");

constexpr uint32_t kMagic         = 0x4F524249u;  // 'ORBI'
constexpr uint32_t kVersion       = 1;
constexpr uint32_t kFlagConnected = 1u << 0;

// 每帧最大转角（弧度）。轴值满推（±1）时 Angle 取这个值。
// 60 Hz 下相当于约 3 rad/s，接近 SpaceMouse 的实际体感，后面按实测调。
constexpr double kAnglePerFrame = 0.05;

// 物理按键数（固件只有左右两个键；每键的单击/双击/长按由 PC 端映射引擎处理）
constexpr long kPhysicalKeys = 2;

class StateSource
{
public:
    bool read(OrbiState& out)
    {
        if (!m_view)
            tryOpen();
        if (!m_view)
            return false;

        const auto* src = static_cast<const OrbiState*>(m_view);
        if (src->magic != kMagic || src->version != kVersion)
            return false;

        std::memcpy(&out, src, sizeof(OrbiState));

        // OrbiStudio 重启后旧映射不会更新，seq 长时间不动就重开一次
        if (src->seq == m_lastSeq) {
            const DWORD now = GetTickCount();
            if (m_lastChange == 0)
                m_lastChange = now;
            else if (now - m_lastChange > 3000)
                reopen();
        } else {
            m_lastSeq    = src->seq;
            m_lastChange = 0;
        }
        return true;
    }

private:
    void tryOpen()
    {
        const DWORD now = GetTickCount();
        if (m_lastAttempt != 0 && now - m_lastAttempt < 500)
            return;
        m_lastAttempt = now;

        HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\OrbiRuntime");
        if (!map)
            return;

        void* view = MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(OrbiState));
        if (!view) {
            CloseHandle(map);
            return;
        }

        m_map            = map;
        m_view           = view;
        m_lastSeq        = 0;
        m_lastChange     = 0;
    }

    void reopen()
    {
        if (m_view) {
            UnmapViewOfFile(m_view);
            m_view = nullptr;
        }
        if (m_map) {
            CloseHandle(static_cast<HANDLE>(m_map));
            m_map = nullptr;
        }
        m_lastChange  = 0;
        m_lastAttempt = 0;
    }

    HANDLE    m_map         = nullptr;
    void*     m_view        = nullptr;
    DWORD     m_lastAttempt = 0;
    uint32_t  m_lastSeq     = 0;
    DWORD     m_lastChange  = 0;
};

StateSource& source()
{
    static StateSource s;
    return s;
}

// ============================================================================
//  通用骨架
// ============================================================================

#define ORBI_REFCOUNT                    \
    ULONG __stdcall AddRef() override    \
    {                                    \
        return static_cast<ULONG>(InterlockedIncrement(&m_ref)); \
    }                                    \
    ULONG __stdcall Release() override   \
    {                                    \
        const LONG r = InterlockedDecrement(&m_ref); \
        if (r == 0)                      \
            delete this;                 \
        return static_cast<ULONG>(r);    \
    }                                    \
    LONG m_ref = 1;

#define ORBI_IDISPATCH_STUB                                                      \
    HRESULT __stdcall GetTypeInfoCount(UINT* p) override                         \
    {                                                                            \
        if (p) *p = 0;   /* 0 = 没有类型信息。给 1 会让某些宿主去取，反而出错 */    \
        return S_OK;                                                             \
    }                                                                            \
    HRESULT __stdcall GetTypeInfo(UINT, LCID, ITypeInfo**) override              \
    {                                                                            \
        return E_NOTIMPL;                                                        \
    }                                                                            \
    HRESULT __stdcall GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override \
    {                                                                            \
        return E_NOTIMPL;                                                        \
    }                                                                            \
    HRESULT __stdcall Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*,   \
                             EXCEPINFO*, UINT*) override                         \
    {                                                                            \
        return E_NOTIMPL;                                                        \
    }

// ============================================================================
//  值对象：Vector3D / AngleAxis
// ============================================================================

class Vector3DImpl final : public IVector3D
{
public:
    Vector3DImpl() = default;

    void set(double x, double y, double z)
    {
        m_x = x;
        m_y = y;
        m_z = z;
    }

    HRESULT __stdcall QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IDispatch)) ||
            IsEqualIID(riid, IID_IVector3D)) {
            *ppv = static_cast<IVector3D*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ORBI_REFCOUNT
    ORBI_IDISPATCH_STUB

    HRESULT __stdcall get_X(double* p) override { if (!p) return E_POINTER; *p = m_x; return S_OK; }
    HRESULT __stdcall put_X(double v) override { m_x = v; return S_OK; }
    HRESULT __stdcall get_Y(double* p) override { if (!p) return E_POINTER; *p = m_y; return S_OK; }
    HRESULT __stdcall put_Y(double v) override { m_y = v; return S_OK; }
    HRESULT __stdcall get_Z(double* p) override { if (!p) return E_POINTER; *p = m_z; return S_OK; }
    HRESULT __stdcall put_Z(double v) override { m_z = v; return S_OK; }
    HRESULT __stdcall get_Length(double* p) override
    {
        if (!p)
            return E_POINTER;
        *p = std::sqrt(m_x * m_x + m_y * m_y + m_z * m_z);
        return S_OK;
    }
    HRESULT __stdcall put_Length(double) override { return S_OK; }  // 只读语义，忽略写入

private:
    double m_x = 0.0;
    double m_y = 0.0;
    double m_z = 0.0;
};

class AngleAxisImpl final : public IAngleAxis
{
public:
    AngleAxisImpl() = default;

    void set(double x, double y, double z, double angle)
    {
        m_x     = x;
        m_y     = y;
        m_z     = z;
        m_angle = angle;
    }

    HRESULT __stdcall QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IDispatch)) ||
            IsEqualIID(riid, IID_IAngleAxis)) {
            *ppv = static_cast<IAngleAxis*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ORBI_REFCOUNT
    ORBI_IDISPATCH_STUB

    HRESULT __stdcall get_X(double* p) override { if (!p) return E_POINTER; *p = m_x; return S_OK; }
    HRESULT __stdcall put_X(double v) override { m_x = v; return S_OK; }
    HRESULT __stdcall get_Y(double* p) override { if (!p) return E_POINTER; *p = m_y; return S_OK; }
    HRESULT __stdcall put_Y(double v) override { m_y = v; return S_OK; }
    HRESULT __stdcall get_Z(double* p) override { if (!p) return E_POINTER; *p = m_z; return S_OK; }
    HRESULT __stdcall put_Z(double v) override { m_z = v; return S_OK; }
    HRESULT __stdcall get_Angle(double* p) override { if (!p) return E_POINTER; *p = m_angle; return S_OK; }
    HRESULT __stdcall put_Angle(double v) override { m_angle = v; return S_OK; }

private:
    double m_x     = 0.0;
    double m_y     = 0.0;
    double m_z     = 0.0;
    double m_angle = 0.0;
};

// ============================================================================
//  Sensor
// ============================================================================

class SensorImpl final : public ISensor
{
public:
    SensorImpl()
        : m_translation(new (std::nothrow) Vector3DImpl()),
          m_rotation(new (std::nothrow) AngleAxisImpl())
    {
    }

    ~SensorImpl()
    {
        if (m_translation)
            m_translation->Release();
        if (m_rotation)
            m_rotation->Release();
    }

    // 弱引用：设备对象活着的时候才有效，不增加它的引用计数（否则循环引用）
    void attachDevice(IDispatch* dev) { m_device = dev; }

    HRESULT __stdcall QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IDispatch)) ||
            IsEqualIID(riid, IID_ISensor)) {
            *ppv = static_cast<ISensor*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ORBI_REFCOUNT
    ORBI_IDISPATCH_STUB

    HRESULT __stdcall get_Translation(IVector3D** pp) override
    {
        if (!pp)
            return E_POINTER;
        if (!m_translation)
            return E_OUTOFMEMORY;

        OrbiState s{};
        const bool ok = source().read(s);
        m_translation->set(ok ? s.axis[0] : 0.0,
                           ok ? s.axis[1] : 0.0,
                           ok ? s.axis[2] : 0.0);

        m_translation->AddRef();
        *pp = m_translation;
        return S_OK;
    }

    HRESULT __stdcall get_Rotation(IAngleAxis** pp) override
    {
        if (!pp)
            return E_POINTER;
        if (!m_rotation)
            return E_OUTOFMEMORY;

        OrbiState s{};
        const bool ok = source().read(s);

        const double rx = ok ? s.axis[3] : 0.0;
        const double ry = ok ? s.axis[4] : 0.0;
        const double rz = ok ? s.axis[5] : 0.0;
        const double mag = std::sqrt(rx * rx + ry * ry + rz * rz);

        if (mag > 1e-9) {
            // 轴角表示：方向 = 归一化角速度向量，角度 = 幅度 × 每帧转角
            m_rotation->set(rx / mag, ry / mag, rz / mag, mag * kAnglePerFrame);
        } else {
            m_rotation->set(0.0, 0.0, 0.0, 0.0);
        }

        m_rotation->AddRef();
        *pp = m_rotation;
        return S_OK;
    }

    HRESULT __stdcall get_Device(IDispatch** pp) override
    {
        if (!pp)
            return E_POINTER;
        *pp = m_device;
        if (m_device)
            m_device->AddRef();
        return S_OK;
    }

    HRESULT __stdcall get_Period(double* p) override
    {
        if (!p)
            return E_POINTER;

        OrbiState s{};
        if (source().read(s)) {
            if (s.period > 1e-6f)
                *p = s.period;
            else if (s.rateHz > 0)
                *p = 1.0 / static_cast<double>(s.rateHz);
            else
                *p = 0.008;
        } else {
            *p = 0.008;
        }
        return S_OK;
    }

private:
    Vector3DImpl* m_translation = nullptr;
    AngleAxisImpl* m_rotation   = nullptr;
    IDispatch*    m_device      = nullptr;
};

// ============================================================================
//  Keyboard
// ============================================================================

class KeyboardImpl final : public IKeyboard
{
public:
    void attachDevice(IDispatch* dev) { m_device = dev; }

    HRESULT __stdcall QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IDispatch)) ||
            IsEqualIID(riid, IID_IKeyboard)) {
            *ppv = static_cast<IKeyboard*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ORBI_REFCOUNT
    ORBI_IDISPATCH_STUB

    HRESULT __stdcall get_Keys(long* p) override
    {
        if (!p)
            return E_POINTER;
        *p = kPhysicalKeys;
        return S_OK;
    }

    HRESULT __stdcall get_ProgrammableKeys(long* p) override
    {
        if (!p)
            return E_POINTER;
        *p = kPhysicalKeys;
        return S_OK;
    }

    HRESULT __stdcall GetKeyLabel(long index, BSTR* p) override
    {
        if (!p)
            return E_POINTER;
        *p = SysAllocString(labelOf(index));
        return *p ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT __stdcall GetKeyName(long index, BSTR* p) override
    {
        if (!p)
            return E_POINTER;
        *p = SysAllocString(index == 0 ? L"Button1" : index == 1 ? L"Button2" : L"Button");
        return *p ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT __stdcall get_Device(IDispatch** pp) override
    {
        if (!pp)
            return E_POINTER;
        *pp = m_device;
        if (m_device)
            m_device->AddRef();
        return S_OK;
    }

    HRESULT __stdcall IsKeyDown(long index, VARIANT_BOOL* p) override
    {
        if (!p)
            return E_POINTER;
        *p = isDown(index) ? VARIANT_TRUE : VARIANT_FALSE;
        return S_OK;
    }

    HRESULT __stdcall IsKeyUp(long index, VARIANT_BOOL* p) override
    {
        if (!p)
            return E_POINTER;
        *p = isDown(index) ? VARIANT_FALSE : VARIANT_TRUE;
        return S_OK;
    }

private:
    // 固件按键位：bit0 左键单击、bit1 左键双击、bit2 左键长按，
    //            bit3 右键单击、bit4 右键双击、bit5 右键长按。
    // 外部应用只关心「这个物理键现在是不是按着」，所以取单击位。
    static bool isDown(long index)
    {
        OrbiState s{};
        if (!source().read(s))
            return false;
        if (index == 0)
            return (s.buttons & (1u << 0)) != 0;
        if (index == 1)
            return (s.buttons & (1u << 3)) != 0;
        return false;
    }

    static const wchar_t* labelOf(long index)
    {
        return index == 0 ? L"Left" : index == 1 ? L"Right" : L"";
    }

    IDispatch* m_device = nullptr;
};

// ============================================================================
//  Device（顶层对象）
// ============================================================================

class DeviceImpl final : public ISimpleDevice
{
public:
    DeviceImpl()
        : m_sensor(new (std::nothrow) SensorImpl()),
          m_keyboard(new (std::nothrow) KeyboardImpl())
    {
        if (m_sensor)
            m_sensor->attachDevice(reinterpret_cast<IDispatch*>(static_cast<ISimpleDevice*>(this)));
        if (m_keyboard)
            m_keyboard->attachDevice(reinterpret_cast<IDispatch*>(static_cast<ISimpleDevice*>(this)));
    }

    ~DeviceImpl()
    {
        if (m_sensor) {
            m_sensor->attachDevice(nullptr);
            m_sensor->Release();
        }
        if (m_keyboard) {
            m_keyboard->attachDevice(nullptr);
            m_keyboard->Release();
        }
    }

    HRESULT __stdcall QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IDispatch)) ||
            IsEqualIID(riid, IID_ISimpleDevice)) {
            *ppv = static_cast<ISimpleDevice*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ORBI_REFCOUNT
    ORBI_IDISPATCH_STUB

    HRESULT __stdcall Connect() override
    {
        // 数据是共享内存里来的，没有真正的「连接」动作。
        // 但必须记住应用调过它，否则 IsConnected 会是 false，很多应用直接放弃。
        m_connected = true;
        return S_OK;
    }

    HRESULT __stdcall Disconnect() override
    {
        m_connected = false;
        return S_OK;
    }

    HRESULT __stdcall get_Sensor(ISensor** pp) override
    {
        if (!pp)
            return E_POINTER;
        *pp = m_sensor;
        if (m_sensor)
            m_sensor->AddRef();
        return m_sensor ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT __stdcall get_Keyboard(IKeyboard** pp) override
    {
        if (!pp)
            return E_POINTER;
        *pp = m_keyboard;
        if (m_keyboard)
            m_keyboard->AddRef();
        return m_keyboard ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT __stdcall get_Type(long* p) override
    {
        if (!p)
            return E_POINTER;
        // 1 = 通用 3D 鼠标。部分应用只判断 Type != 0。
        *p = 1;
        return S_OK;
    }

    HRESULT __stdcall get_IsConnected(VARIANT_BOOL* p) override
    {
        if (!p)
            return E_POINTER;
        OrbiState s{};
        const bool live = source().read(s) && (s.flags & kFlagConnected) != 0;
        *p = (m_connected && live) ? VARIANT_TRUE : VARIANT_FALSE;
        return S_OK;
    }

    HRESULT __stdcall LoadPreferences(BSTR) override { return S_OK; }
    HRESULT __stdcall WriteActions(IDispatch*) override { return S_OK; }
    HRESULT __stdcall WriteImages(IDispatch*) override { return S_OK; }

private:
    SensorImpl*   m_sensor    = nullptr;
    KeyboardImpl* m_keyboard  = nullptr;
    bool          m_connected = false;
};

// ============================================================================
//  TDxInfo / ActionNode / ActionImage
// ============================================================================

class TDxInfoImpl final : public ITDxInfo
{
public:
    HRESULT __stdcall QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IDispatch)) ||
            IsEqualIID(riid, IID_ITDxInfo)) {
            *ppv = static_cast<ITDxInfo*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ORBI_REFCOUNT
    ORBI_IDISPATCH_STUB

    HRESULT __stdcall RevisionNumber(BSTR* p) override
    {
        if (!p)
            return E_POINTER;
        // 报一个与所替代版本同代的号，避免应用做版本比较时直接放弃
        *p = SysAllocString(L"1.3.26267.121");
        return *p ? S_OK : E_OUTOFMEMORY;
    }
};

class ActionNodeImpl final : public IActionNode
{
public:
    HRESULT __stdcall QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IDispatch)) ||
            IsEqualIID(riid, IID_IActionNode)) {
            *ppv = static_cast<IActionNode*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ORBI_REFCOUNT
    ORBI_IDISPATCH_STUB

    HRESULT __stdcall get_Children(IDispatch** pp) override
    {
        if (!pp)
            return E_POINTER;
        *pp = nullptr;
        return S_FALSE;
    }
};

class ActionImageImpl final : public IActionImage
{
public:
    HRESULT __stdcall QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IDispatch)) ||
            IsEqualIID(riid, IID_IActionImage)) {
            *ppv = static_cast<IActionImage*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ORBI_REFCOUNT
    ORBI_IDISPATCH_STUB

    HRESULT __stdcall get_Source(BSTR* p) override
    {
        if (!p)
            return E_POINTER;
        *p = SysAllocString(L"");
        return *p ? S_OK : E_OUTOFMEMORY;
    }
};

// ============================================================================
//  类厂
// ============================================================================

LONG g_objectCount = 0;
LONG g_lockCount   = 0;

IUnknown* createByClsid(REFCLSID clsid)
{
    if (IsEqualCLSID(clsid, CLSID_Device))
        return static_cast<ISimpleDevice*>(new (std::nothrow) DeviceImpl());
    if (IsEqualCLSID(clsid, CLSID_Sensor))
        return static_cast<ISensor*>(new (std::nothrow) SensorImpl());
    if (IsEqualCLSID(clsid, CLSID_Keyboard))
        return static_cast<IKeyboard*>(new (std::nothrow) KeyboardImpl());
    if (IsEqualCLSID(clsid, CLSID_Vector3D))
        return static_cast<IVector3D*>(new (std::nothrow) Vector3DImpl());
    if (IsEqualCLSID(clsid, CLSID_AngleAxis))
        return static_cast<IAngleAxis*>(new (std::nothrow) AngleAxisImpl());
    if (IsEqualCLSID(clsid, CLSID_TDxInfo))
        return static_cast<ITDxInfo*>(new (std::nothrow) TDxInfoImpl());
    if (IsEqualCLSID(clsid, CLSID_ActionNode))
        return static_cast<IActionNode*>(new (std::nothrow) ActionNodeImpl());
    if (IsEqualCLSID(clsid, CLSID_ActionImage))
        return static_cast<IActionImage*>(new (std::nothrow) ActionImageImpl());
    return nullptr;
}

class ClassFactory final : public IClassFactory
{
public:
    explicit ClassFactory(REFCLSID clsid) : m_clsid(clsid) {}

    HRESULT __stdcall QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(IClassFactory))) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG __stdcall AddRef() override
    {
        return static_cast<ULONG>(InterlockedIncrement(&m_ref));
    }

    ULONG __stdcall Release() override
    {
        const LONG r = InterlockedDecrement(&m_ref);
        if (r == 0)
            delete this;
        return static_cast<ULONG>(r);
    }

    HRESULT __stdcall CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override
    {
        if (ppv)
            *ppv = nullptr;
        if (outer)
            return CLASS_E_NOAGGREGATION;
        if (!ppv)
            return E_POINTER;

        IUnknown* obj = createByClsid(m_clsid);
        if (!obj)
            return CLASS_E_CLASSNOTAVAILABLE;

        const HRESULT hr = obj->QueryInterface(riid, ppv);
        obj->Release();
        return hr;
    }

    HRESULT __stdcall LockServer(BOOL lock) override
    {
        if (lock)
            InterlockedIncrement(&g_lockCount);
        else
            InterlockedDecrement(&g_lockCount);
        return S_OK;
    }

private:
    LONG  m_ref = 1;
    CLSID m_clsid;
};

// ============================================================================
//  按用户 HKCU 注册（不需要管理员，卸载就是删几个键）
// ============================================================================

struct CoClassEntry
{
    const CLSID*         clsid;
    const wchar_t*       progId;
    const wchar_t*       description;
};

const CoClassEntry kEntries[] = {
    {&CLSID_Device, L"TDxInput.Device", L"3Dconnexion 3D Mouse"},
    {&CLSID_Sensor, L"TDxInput.Sensor", L"Sensor Object"},
    {&CLSID_Keyboard, L"TDxInput.Keyboard", L"Keyboard Object"},
    {&CLSID_Vector3D, L"TDxInput.Vector3D", L"Vector3D Object"},
    {&CLSID_AngleAxis, L"TDxInput.AngleAxis", L"AngleAxis Object"},
    {&CLSID_TDxInfo, L"TDxInput.TDxInfo", L"TDxInfo Object"},
    {&CLSID_ActionNode, L"TDxInput.IActionNode", L"ActionNode Object"},
    {&CLSID_ActionImage, L"TDxInput.IActionImage", L"ActionImage Object"},
};

HINSTANCE g_hinst = nullptr;

bool writeValue(HKEY root, const std::wstring& sub, const wchar_t* name, const wchar_t* value)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, sub.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return false;

    const DWORD bytes = value ? static_cast<DWORD>((wcslen(value) + 1) * sizeof(wchar_t)) : 0;
    const LONG  err   = RegSetValueExW(key, name, 0, REG_SZ,
                                       reinterpret_cast<const BYTE*>(value ? value : L""), bytes);
    RegCloseKey(key);
    return err == ERROR_SUCCESS;
}

std::wstring clsidToText(const CLSID& clsid)
{
    wchar_t buf[64] = {};
    StringFromGUID2(clsid, buf, 64);
    return buf;
}

std::wstring modulePath()
{
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(g_hinst, path, MAX_PATH);
    return path;
}

HRESULT registerServer()
{
    const std::wstring dll = modulePath();

    for (const auto& e : kEntries) {
        const std::wstring clsid = clsidToText(*e.clsid);
        const std::wstring base  = L"Software\\Classes\\CLSID\\" + clsid;

        writeValue(HKEY_CURRENT_USER, base, nullptr, e.description);

        // 关键一步：让系统在加载这个 CLSID 时找到我们的 DLL
        writeValue(HKEY_CURRENT_USER, base + L"\\InprocServer32", nullptr, dll.c_str());
        writeValue(HKEY_CURRENT_USER, base + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
        writeValue(HKEY_CURRENT_USER, base + L"\\ProgID", nullptr, e.progId);
        writeValue(HKEY_CURRENT_USER, base + L"\\VersionIndependentProgID", nullptr, e.progId);
        writeValue(HKEY_CURRENT_USER, base + L"\\Programmable", nullptr, L"");

        // ProgID → CLSID（覆盖掉 3Dconnexion 在 HKLM 的那份，指向同一个 CLSID，无害）
        const std::wstring prog = std::wstring(L"Software\\Classes\\") + e.progId;
        writeValue(HKEY_CURRENT_USER, prog, nullptr, e.description);
        writeValue(HKEY_CURRENT_USER, prog + L"\\CLSID", nullptr, clsid.c_str());
    }
    return S_OK;
}

void deleteTree(HKEY root, const std::wstring& sub)
{
    RegDeleteTreeW(root, sub.c_str());
}

HRESULT unregisterServer()
{
    for (const auto& e : kEntries) {
        const std::wstring clsid = clsidToText(*e.clsid);
        deleteTree(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" + clsid);
        deleteTree(HKEY_CURRENT_USER, std::wstring(L"Software\\Classes\\") + e.progId);
    }
    return S_OK;
}

}  // namespace

// ============================================================================
//  DLL 导出
// ============================================================================

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_hinst = inst;
        DisableThreadLibraryCalls(inst);

        // 诊断：证明到底有没有宿主来加载我们
        wchar_t path[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, path);
        wcscat_s(path, MAX_PATH, L"orbi-tdx.log");
        if (FILE* f = _wfopen(path, L"a")) {
            wchar_t host[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, host, MAX_PATH);
            SYSTEMTIME st{};
            GetLocalTime(&st);
            fwprintf(f, L"%04u-%02u-%02u %02u:%02u:%02u  ATTACH  host=%ls  pid=%lu\n",
                     st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, host,
                     GetCurrentProcessId());
            fclose(f);
        }
    }
    return TRUE;
}

// 导出名必须叫 DllGetClassObject / DllCanUnloadNow / DllRegisterServer /
// DllUnregisterServer，但 Windows SDK 的 ole2.h 已经把它们声明成了 dllimport，
// 同名定义会撞车（C2375）。所以源码里用 OrbiXxx 命名，由 TdxShim.def 映射过去。

extern "C" HRESULT __stdcall OrbiDllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv)
{
    if (!ppv)
        return E_POINTER;
    *ppv = nullptr;

    if (!IsEqualIID(riid, __uuidof(IClassFactory)) && !IsEqualIID(riid, __uuidof(IUnknown)))
        return E_NOINTERFACE;

    // 只有我们知道的那几个 CLSID 才应答
    bool known = false;
    for (const auto& e : kEntries) {
        if (IsEqualCLSID(clsid, *e.clsid)) {
            known = true;
            break;
        }
    }
    if (!known)
        return CLASS_E_CLASSNOTAVAILABLE;

    auto* factory = new (std::nothrow) ClassFactory(clsid);
    if (!factory)
        return E_OUTOFMEMORY;

    const HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

extern "C" HRESULT __stdcall OrbiDllCanUnloadNow()
{
    return (g_objectCount == 0 && g_lockCount == 0) ? S_OK : S_FALSE;
}

extern "C" HRESULT __stdcall OrbiDllRegisterServer()
{
    return registerServer();
}

extern "C" HRESULT __stdcall OrbiDllUnregisterServer()
{
    return unregisterServer();
}
