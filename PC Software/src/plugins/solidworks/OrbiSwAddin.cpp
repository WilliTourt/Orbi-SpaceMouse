#include "OrbiSwAddin.h"

#include <cstdio>
#include <cstdarg>
#include <cmath>
#include <cstring>
#include <string>

using namespace orbi::core;

namespace {

constexpr UINT_PTR kTimerId   = 0x4F52u;   // 'OR'
constexpr UINT     kTimerMs   = 8;         // ~125Hz，够用且不占 CPU

// 姿态 → SolidWorks 旋转的换算系数。
// 这些值决定了"推到底能转多快"，后面会挪进配置。
constexpr double kRotateGain  = 0.055;
constexpr double kPanGain     = 60.0;
constexpr double kZoomGain    = 0.030;

COrbiSwAddin* g_self = nullptr;   // 供窗口过程回指

void logLine(const char* fmt, ...)
{
    // 调试日志写到 %TEMP%\OrbiSwAddin.log
    static char path[MAX_PATH] = {};
    if (!path[0]) {
        char tmp[MAX_PATH] = {};
        GetTempPathA(MAX_PATH, tmp);
        std::snprintf(path, sizeof(path), "%sOrbiSwAddin.log", tmp);
    }

    FILE* f = nullptr;
    if (fopen_s(&f, path, "a") != 0 || !f)
        return;

    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

}  // namespace

// ------------------------------------------------------------------ ctor

COrbiSwAddin::COrbiSwAddin()
{
    logLine("[orbi] COrbiSwAddin ctor");
}

COrbiSwAddin::~COrbiSwAddin()
{
    logLine("[orbi] COrbiSwAddin dtor");

    if (m_typeInfo) {
        m_typeInfo->Release();
        m_typeInfo = nullptr;
    }
    if (m_tlb) {
        m_tlb->Release();
        m_tlb = nullptr;
    }
    if (m_view) {
        m_view->Release();
        m_view = nullptr;
    }
    if (m_sw) {
        m_sw->Release();
        m_sw = nullptr;
    }
}

// ------------------------------------------------------------------ IUnknown

namespace {

// SolidWorks 2026 在激活 add-in 前会 QI 这几个"broker"接口。
// 名字来自 HKLM\SOFTWARE\Classes\Interface，签名在 swpublished.tlb 里。
const GUID kIID_SwPointInferenceBroker        =
    { 0x043ABA21, 0xBC20, 0x4C46, { 0xA8, 0xD4, 0xC8, 0xC0, 0xB6, 0x77, 0x07, 0xA9 } };
const GUID kIID_SwAddinBroker                 =
    { 0xF8D48077, 0x9710, 0x4661, { 0x81, 0xAF, 0x5A, 0xFB, 0x30, 0x00, 0x0E, 0x99 } };
const GUID kIID_SwAddinLicenseManager         =
    { 0x1C0CCD98, 0x368B, 0x4CD3, { 0xB1, 0x68, 0x90, 0x13, 0x95, 0x22, 0x46, 0x93 } };
const GUID kIID_SwAddinAdvancedOptionBroker   =
    { 0xE6B7D1B1, 0x8A1A, 0x468F, { 0xAF, 0x16, 0x98, 0xCE, 0xFE, 0xA0, 0x92, 0x66 } };
const GUID kIID_SwPEManager                   =
    { 0xBD338499, 0x242A, 0x4413, { 0x91, 0x93, 0x5E, 0xB6, 0x18, 0xC2, 0xDF, 0xAD } };

}  // namespace

HRESULT COrbiSwAddin::QueryInterface(REFIID riid, void** ppv)
{
    if (!ppv)
        return E_POINTER;

    OLECHAR buf[64] = {};
    StringFromGUID2(riid, buf, 64);

    if (riid == IID_IUnknown || riid == IID_IDispatch || riid == IID_ISwAddin) {
        logLine("[orbi] QI %ls -> OK", buf);
        *ppv = static_cast<ISwAddin*>(this);
        AddRef();
        return S_OK;
    }

    // 只实现 ISwPEManager —— 实测 TDxSW64 也只认这一个，
    // 其余四个 broker 它一律 E_NOINTERFACE，说明不是必需的。
    if (riid == kIID_SwPEManager) {
        logLine("[orbi] QI %ls -> OK (ISwPEManager)", buf);
        *ppv = static_cast<IDispatch*>(this);
        AddRef();
        return S_OK;
    }

    logLine("[orbi] QI %ls -> E_NOINTERFACE", buf);
    *ppv = nullptr;
    return E_NOINTERFACE;
}

ULONG COrbiSwAddin::AddRef()
{
    return ULONG(InterlockedIncrement(&m_ref));
}

ULONG COrbiSwAddin::Release()
{
    const LONG r = InterlockedDecrement(&m_ref);
    if (r == 0)
        delete this;
    return ULONG(r);
}

// ------------------------------------------------------------------ IDispatch

ITypeLib* COrbiSwAddin::typeLib()
{
    if (m_tlb)
        return m_tlb;

    static const GUID kLibIdSldWorks =
        { 0x83A33D31, 0x27C5, 0x11CE, { 0xBF, 0xD4, 0x00, 0x40, 0x05, 0x13, 0xBB, 0x57 } };

    ITypeLib* lib = nullptr;
    HRESULT hr = LoadRegTypeLib(kLibIdSldWorks, 0, 0, LOCALE_USER_DEFAULT, &lib);
    if (FAILED(hr) || !lib) {
        logLine("[orbi] LoadRegTypeLib failed hr=0x%08X", unsigned(hr));
        return nullptr;
    }
    m_tlb = lib;
    logLine("[orbi] sldworks type lib loaded");
    return m_tlb;
}

ITypeInfo* COrbiSwAddin::addinTypeInfo()
{
    if (m_typeInfo)
        return m_typeInfo;

    ITypeLib* lib = typeLib();
    if (!lib)
        return nullptr;

    ITypeInfo* ti = nullptr;
    const HRESULT hr = lib->GetTypeInfoOfGuid(IID_ISwAddin, &ti);
    if (FAILED(hr) || !ti) {
        logLine("[orbi] GetTypeInfoOfGuid(ISwAddin) failed hr=0x%08X", unsigned(hr));
        return nullptr;
    }
    m_typeInfo = ti;
    logLine("[orbi] ISwAddin type info ready");
    return m_typeInfo;
}

HRESULT COrbiSwAddin::GetTypeInfoCount(UINT* pctinfo)
{
    logLine("[orbi] GetTypeInfoCount called");
    if (pctinfo)
        *pctinfo = 1;
    return S_OK;
}

HRESULT COrbiSwAddin::GetTypeInfo(UINT iTInfo, LCID, ITypeInfo** ppTInfo)
{
    if (!ppTInfo)
        return E_POINTER;
    *ppTInfo = nullptr;

    if (iTInfo != 0)
        return DISP_E_BADINDEX;

    // 懒加载：第一次被问才去读类型库。
    // 用 LoadTypeLib 直接读文件，不用 LoadRegTypeLib —— 后者对 swpublished
    // 返回 TYPE_E_LIBNOTREGISTERED，之前就是这么崩的。
    if (!m_typeInfo) {
        logLine("[orbi] GetTypeInfo(0) -> loading swpublished.tlb");

        static const wchar_t* kCandidates[] = {
            L"D:\\SolidWorks 2026\\SOLIDWORKS\\swpublished.tlb",
            L"D:\\SolidWorks 2025\\SOLIDWORKS\\swpublished.tlb",
            L"C:\\Program Files\\SOLIDWORKS Corp\\SOLIDWORKS\\swpublished.tlb",
        };

        ITypeLib* lib = nullptr;
        for (const wchar_t* p : kCandidates) {
            if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES)
                continue;
            if (SUCCEEDED(LoadTypeLibEx(p, REGKIND_NONE, &lib)) && lib)
                break;
            lib = nullptr;
        }

        if (lib) {
            const HRESULT hr = lib->GetTypeInfoOfGuid(IID_ISwAddin, &m_typeInfo);
            lib->Release();
            logLine("[orbi] GetTypeInfoOfGuid(ISwAddin) hr=0x%08X ti=%p",
                    unsigned(hr), (void*)m_typeInfo);
        } else {
            logLine("[orbi] swpublished.tlb not found");
        }
    }

    if (!m_typeInfo)
        return E_NOTIMPL;

    m_typeInfo->AddRef();
    *ppTInfo = m_typeInfo;
    return S_OK;
}

HRESULT COrbiSwAddin::GetIDsOfNames(REFIID, LPOLESTR* names, UINT cNames,
                                    LCID, DISPID* dispId)
{
    if (!names || !dispId || cNames == 0)
        return E_INVALIDARG;

    // SolidWorks 可能用名字查，也可能直接用 DISPID=1/2。
    // 两边都支持。
    struct Entry { const wchar_t* name; DISPID id; };
    static const Entry kEntries[] = {
        // ISwAddin
        { L"ConnectToSW",      1 },
        { L"DisconnectFromSW", 2 },
        // broker 接口（dispinterface）里的方法名
        { L"IdentifyToSW",           1 },
        { L"GetInferencePoints",     1 },
        { L"GetSelectedObjectsBBox", 2 },
    };

    for (UINT i = 0; i < cNames; ++i) {
        dispId[i] = DISPID_UNKNOWN;
        for (const auto& e : kEntries) {
            if (_wcsicmp(names[i], e.name) == 0) {
                dispId[i] = e.id;
                break;
            }
        }
        if (dispId[i] == DISPID_UNKNOWN) {
            logLine("[orbi] GetIDsOfNames: unknown name %ls", names[i]);
            return DISP_E_UNKNOWNNAME;
        }
        logLine("[orbi] GetIDsOfNames: %ls -> %ld", names[i], dispId[i]);
    }
    return S_OK;
}

HRESULT COrbiSwAddin::Invoke(DISPID id, REFIID riid, LCID, WORD flags,
                             DISPPARAMS* dp, VARIANT* result,
                             EXCEPINFO*, UINT*)
{
    if (result)
        VariantInit(result);

    OLECHAR riidBuf[64] = {};
    StringFromGUID2(riid, riidBuf, 64);
    logLine("[orbi] Invoke dispid=%ld riid=%ls flags=0x%04X cArgs=%u",
            id, riidBuf, unsigned(flags), dp ? dp->cArgs : 0u);

    if (flags & DISPATCH_METHOD) {

        // 同一对象上 ISwAddin 和 ISwPEManager 的 DISPID 都从 1 开始，
        // 只能靠 riid 区分。
        if (riid == kIID_SwPEManager) {
            switch (id) {
                case 1:   // ISwPEManager::IdentifyToSW
                    logLine("[orbi] ISwPEManager::IdentifyToSW  cArgs=%u",
                            dp ? dp->cArgs : 0u);
                    if (result)
                        result->vt = VT_EMPTY;
                    return S_OK;
                default:
                    logLine("[orbi] ISwPEManager::dispid=%ld -> E_NOTIMPL", id);
                    return E_NOTIMPL;
            }
        }

        switch (id) {
            case 1: {   // ConnectToSW(IDispatch* pSw, long cookie)
                if (!dp || dp->cArgs < 1)
                    return DISP_E_BADPARAMCOUNT;

                // DISPPARAMS 的参数是倒序：rgvarg[0] 是最后一个参数
                IDispatch* sw = nullptr;
                long cookie = 0;

                if (dp->cArgs >= 1 && dp->rgvarg[0].vt == VT_I4)
                    cookie = dp->rgvarg[0].lVal;
                if (dp->cArgs >= 2 && dp->rgvarg[1].vt == VT_DISPATCH)
                    sw = dp->rgvarg[1].pdispVal;

                return ConnectToSW(sw, cookie);
            }
            case 2:     // DisconnectFromSW()
                return DisconnectFromSW();
            default:
                break;
        }
    }

    // broker 接口（GetInferencePoints / GetSelectedObjectsBBox / IdentifyToSW 等）
    // 我们不提供实际能力，但接口存在。返回 E_NOTIMPL 让 SolidWorks 知道"有这个接口但不支持"。
    logLine("[orbi] Invoke dispid=%ld -> E_NOTIMPL (broker stub)", id);
    return E_NOTIMPL;
}

// ------------------------------------------------------------------ 生命周期

HRESULT COrbiSwAddin::ConnectToSW(IDispatch* pSw, long cookie)
{
    logLine("[orbi] ConnectToSW  pSw=%p cookie=%ld", (void*)pSw, cookie);

    if (!pSw)
        return E_INVALIDARG;

    if (m_inited) {
        logLine("[orbi] already connected");
        return S_OK;
    }

    m_sw = pSw;
    m_sw->AddRef();
    m_cookie = cookie;

    // 打开共享内存（主程序可能还没起，tick 里会重试）
    m_shared.open();

    // 挂到 SolidWorks 主窗口的消息循环上，保证所有 API 调用在它的主线程
    m_hwnd = findMainWindow();
    logLine("[orbi] main hwnd = %p", (void*)m_hwnd);

    if (m_hwnd) {
        g_self   = this;
        m_oldProc = (WNDPROC)SetWindowLongPtrW(m_hwnd, GWLP_WNDPROC,
                                               (LONG_PTR)wndProcStatic);
        m_timerId = SetTimer(m_hwnd, kTimerId, kTimerMs, nullptr);
        logLine("[orbi] subclassed, timer=%llu", (unsigned long long)m_timerId);
    } else {
        logLine("[orbi] WARN: no main window, will not drive the view");
    }

    m_inited = true;
    return S_OK;
}

HRESULT COrbiSwAddin::DisconnectFromSW()
{
    logLine("[orbi] DisconnectFromSW");

    if (m_hwnd) {
        if (m_timerId)
            KillTimer(m_hwnd, m_timerId);
        m_timerId = 0;

        if (m_oldProc)
            SetWindowLongPtrW(m_hwnd, GWLP_WNDPROC, (LONG_PTR)m_oldProc);
        m_oldProc = nullptr;
        m_hwnd    = nullptr;
    }
    g_self = nullptr;

    m_shared.close();

    if (m_view) {
        m_view->Release();
        m_view = nullptr;
    }
    if (m_sw) {
        m_sw->Release();
        m_sw = nullptr;
    }

    m_inited = false;
    return S_OK;
}

// ------------------------------------------------------------------ 诊断桩

#define ORBI_PROBE(N)                                                     \
    HRESULT COrbiSwAddin::Probe##N()                                      \
    {                                                                     \
        logLine("[orbi] vtable[" #N "] called");                          \
        return S_OK;                                                      \
    }

ORBI_PROBE(9)
ORBI_PROBE(10)
ORBI_PROBE(11)
ORBI_PROBE(12)
ORBI_PROBE(13)
ORBI_PROBE(14)
ORBI_PROBE(15)

#undef ORBI_PROBE

// ------------------------------------------------------------------ 窗口过程

LRESULT CALLBACK COrbiSwAddin::wndProcStatic(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    COrbiSwAddin* self = g_self;

    if (self && msg == WM_TIMER && wp == self->m_timerId) {
        self->tick();
        return 0;
    }

    if (self && self->m_oldProc)
        return CallWindowProcW(self->m_oldProc, h, msg, wp, lp);

    return DefWindowProcW(h, msg, wp, lp);
}

// ------------------------------------------------------------------ 主循环

void COrbiSwAddin::tick()
{
    if (!m_shared.isOpen()) {
        if (!m_shared.open())
            return;
    }

    OrbiSharedState s;
    if (!m_shared.read(s))
        return;

    if (s.seq == m_lastSeq)
        return;
    m_lastSeq = s.seq;

    if (!(s.flags & FlagConnected))
        return;

    updateViewFromDevice();
}

void COrbiSwAddin::updateViewFromDevice()
{
    OrbiSharedState s;
    if (!m_shared.read(s))
        return;

    // 姿态是否真的有输入（死区之外）
    const double rx = s.axis[3], ry = s.axis[4], rz = s.axis[5];
    const double tx = s.axis[0], ty = s.axis[2], tz = s.axis[1];

    const bool hasRot  = (std::fabs(rx) + std::fabs(ry) + std::fabs(rz)) > 0.02;
    const bool hasPan  = (std::fabs(tx) + std::fabs(ty)) > 0.02;
    const bool hasZoom = std::fabs(tz) > 0.02;

    if (!hasRot && !hasPan && !hasZoom)
        return;

    IDispatch* view = acquireActiveView();
    if (!view)
        return;

    VARIANT v[3];

    if (hasRot) {
        VariantInit(&v[0]); v[0].vt = VT_R8; v[0].dblVal = rx * kRotateGain;
        VariantInit(&v[1]); v[1].vt = VT_R8; v[1].dblVal = ry * kRotateGain;
        VariantInit(&v[2]); v[2].vt = VT_R8; v[2].dblVal = rz * kRotateGain;
        callMethod(view, L"Rotation3D", 3, v);
    }

    if (hasPan) {
        VariantInit(&v[0]); v[0].vt = VT_R8; v[0].dblVal = tx * kPanGain;
        VariantInit(&v[1]); v[1].vt = VT_R8; v[1].dblVal = ty * kPanGain;
        callMethod(view, L"TranslateBy", 2, v);
    }

    if (hasZoom) {
        VariantInit(&v[0]);
        v[0].vt     = VT_R8;
        v[0].dblVal = 1.0 + tz * kZoomGain;
        callMethod(view, L"ZoomByFactor", 1, v);
    }

    view->Release();
}

// ------------------------------------------------------------------ SolidWorks API 调用

IDispatch* COrbiSwAddin::acquireActiveView()
{
    if (!m_sw)
        return nullptr;

    // ISldWorks::IActiveDoc2
    DISPID idDoc = m_dispActiveDoc2;
    if (!idDoc) {
        LPOLESTR n = const_cast<LPOLESTR>(L"IActiveDoc2");
        if (FAILED(m_sw->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &idDoc)))
            return nullptr;
        m_dispActiveDoc2 = idDoc;
    }

    VARIANT vDoc;
    VariantInit(&vDoc);
    DISPPARAMS dp{};
    if (FAILED(m_sw->Invoke(idDoc, IID_NULL, LOCALE_USER_DEFAULT,
                            DISPATCH_PROPERTYGET, &dp, &vDoc, nullptr, nullptr)))
        return nullptr;

    if (vDoc.vt != VT_DISPATCH || !vDoc.pdispVal) {
        VariantClear(&vDoc);
        return nullptr;   // 没有打开的文档
    }

    IDispatch* doc = vDoc.pdispVal;
    doc->AddRef();
    VariantClear(&vDoc);

    // IModelDoc2::IActiveView
    DISPID idView = m_dispActiveView;
    if (!idView) {
        LPOLESTR n = const_cast<LPOLESTR>(L"IActiveView");
        if (FAILED(doc->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &idView))) {
            doc->Release();
            return nullptr;
        }
        m_dispActiveView = idView;
    }

    VARIANT vView;
    VariantInit(&vView);
    if (FAILED(doc->Invoke(idView, IID_NULL, LOCALE_USER_DEFAULT,
                           DISPATCH_PROPERTYGET, &dp, &vView, nullptr, nullptr))) {
        doc->Release();
        return nullptr;
    }

    IDispatch* view = nullptr;
    if (vView.vt == VT_DISPATCH && vView.pdispVal) {
        view = vView.pdispVal;
        view->AddRef();
    }
    VariantClear(&vView);
    doc->Release();

    return view;
}

HRESULT COrbiSwAddin::callMethod(IDispatch* obj, const wchar_t* name,
                                 int argc, VARIANT* args)
{
    if (!obj)
        return E_POINTER;

    DISPID id = 0;
    LPOLESTR n = const_cast<LPOLESTR>(name);
    if (FAILED(obj->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id)))
        return E_FAIL;

    // DISPPARAMS 的参数是倒序
    VARIANT reversed[3];
    for (int i = 0; i < argc && i < 3; ++i)
        reversed[i] = args[argc - 1 - i];

    DISPPARAMS dp{};
    dp.cArgs  = UINT(argc);
    dp.rgvarg = reversed;

    VARIANT result;
    VariantInit(&result);
    const HRESULT hr = obj->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT,
                                   DISPATCH_METHOD, &dp, &result, nullptr, nullptr);
    VariantClear(&result);
    return hr;
}

IDispatch* COrbiSwAddin::getPropertyDispatch(IDispatch* obj, const wchar_t* name)
{
    if (!obj)
        return nullptr;

    DISPID id = 0;
    LPOLESTR n = const_cast<LPOLESTR>(name);
    if (FAILED(obj->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id)))
        return nullptr;

    DISPPARAMS dp{};
    VARIANT v;
    VariantInit(&v);
    if (FAILED(obj->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT,
                           DISPATCH_PROPERTYGET, &dp, &v, nullptr, nullptr)))
        return nullptr;

    IDispatch* out = nullptr;
    if (v.vt == VT_DISPATCH && v.pdispVal) {
        out = v.pdispVal;
        out->AddRef();
    }
    VariantClear(&v);
    return out;
}

// ------------------------------------------------------------------ 找主窗口

namespace {

struct FindCtx
{
    DWORD pid;
    HWND  hwnd;
};

BOOL CALLBACK enumProc(HWND h, LPARAM lp)
{
    auto* ctx = reinterpret_cast<FindCtx*>(lp);

    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != ctx->pid || !IsWindowVisible(h))
        return TRUE;

    // 只要没有父窗口的顶层窗口
    if (GetWindow(h, GW_OWNER) != nullptr)
        return TRUE;

    wchar_t title[256] = {};
    GetWindowTextW(h, title, 255);
    if (wcslen(title) == 0)
        return TRUE;

    ctx->hwnd = h;
    return FALSE;
}

}  // namespace

HWND COrbiSwAddin::findMainWindow()
{
    // 优先问 SolidWorks 自己
    if (m_sw) {
        DISPID id = 0;
        LPOLESTR n = const_cast<LPOLESTR>(L"GetHWnd");
        if (SUCCEEDED(m_sw->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id))) {
            DISPPARAMS dp{};
            VARIANT v;
            VariantInit(&v);
            if (SUCCEEDED(m_sw->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT,
                                       DISPATCH_METHOD, &dp, &v, nullptr, nullptr))) {
                HWND h = nullptr;
                if (v.vt == VT_I4)
                    h = reinterpret_cast<HWND>(intptr_t(v.lVal));
                else if (v.vt == VT_I8)
                    h = reinterpret_cast<HWND>(intptr_t(v.llVal));
                VariantClear(&v);
                if (h && IsWindow(h))
                    return h;
            } else {
                VariantClear(&v);
            }
        }
    }

    // 兜底：按当前进程找顶层可见窗口
    FindCtx ctx{ GetCurrentProcessId(), nullptr };
    EnumWindows(enumProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.hwnd;
}
