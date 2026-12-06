// ATL 版的模块入口。DllMain / 类厂 / 注册 / 反注册。

#include "OrbiSwAtl.h"

#include <olectl.h>
#include <new>
#include <string>

namespace {

HMODULE g_module = nullptr;
LONG    g_locks  = 0;

// ★ 只用一个最小的 CAtlModule。
//   CAtlDllModuleT 的 DllMain 会动进程级状态（窗口类/钩子/注册表），
//   实测会把 SolidWorks 的 Design Checker 带崩 —— 那是同进程的另一个 add-in。
//   我们只需要 _pAtlModule 非空即可（CComObject 的 Lock/Unlock 要用）。
class COrbiAtlModule : public CAtlModuleT<COrbiAtlModule>
{
public:
    COrbiAtlModule() = default;
    ~COrbiAtlModule() = default;
};

COrbiAtlModule _AtlModule;

const wchar_t* kClsidStr   = L"{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}";
const wchar_t* kSubKeyClsid   = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}";
const wchar_t* kSubKeyInproc  = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}\\InprocServer32";
const wchar_t* kSubKeyAddin   = L"SOFTWARE\\SolidWorks\\Addins\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}";
const wchar_t* kSubKeyStartup = L"Software\\SolidWorks\\AddInsStartup\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}";
const wchar_t* kSubKeyProgId  = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}\\ProgID";
const wchar_t* kSubKeyProgIdVI= L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}\\VersionIndependentProgID";
const wchar_t* kSubKeyProgram = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}\\Programmable";
const wchar_t* kSubKeyTypeLib = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}\\TypeLib";
const wchar_t* kProgId        = L"Orbi.SwAddin.1";
const wchar_t* kProgIdVI      = L"Orbi.SwAddin";
const wchar_t* kProgIdKey     = L"SOFTWARE\\Classes\\Orbi.SwAddin.1\\CLSID";
const wchar_t* kProgIdVIKey   = L"SOFTWARE\\Classes\\Orbi.SwAddin\\CLSID";

std::wstring modulePath()
{
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(g_module, buf, MAX_PATH);
    return buf;
}

bool setString(HKEY root, const wchar_t* sub, const wchar_t* name, const wchar_t* value)
{
    HKEY k = nullptr;
    if (RegCreateKeyExW(root, sub, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    const DWORD cb = DWORD((wcslen(value) + 1) * sizeof(wchar_t));
    const bool ok = RegSetValueExW(k, name, 0, REG_SZ,
                                   reinterpret_cast<const BYTE*>(value), cb) == ERROR_SUCCESS;
    RegCloseKey(k);
    return ok;
}

bool setDword(HKEY root, const wchar_t* sub, const wchar_t* name, DWORD value)
{
    HKEY k = nullptr;
    if (RegCreateKeyExW(root, sub, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    const bool ok = RegSetValueExW(k, name, 0, REG_DWORD,
                                   reinterpret_cast<const BYTE*>(&value), sizeof(value)) == ERROR_SUCCESS;
    RegCloseKey(k);
    return ok;
}

bool createKey(HKEY root, const wchar_t* sub)
{
    HKEY k = nullptr;
    if (RegCreateKeyExW(root, sub, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    RegCloseKey(k);
    return true;
}

// ------------------------------------------------------------------ 类厂

class CFactory : public IClassFactory
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ULONG(InterlockedIncrement(&m_ref));
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG r = InterlockedDecrement(&m_ref);
        if (r == 0)
            delete this;
        return ULONG(r);
    }

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override
    {
        if (ppv)
            *ppv = nullptr;
        if (outer)
            return CLASS_E_NOAGGREGATION;

        CComObject<COrbiSwAddin>* obj = nullptr;
        HRESULT hr = CComObject<COrbiSwAddin>::CreateInstance(&obj);
        if (FAILED(hr))
            return hr;

        obj->AddRef();
        hr = obj->QueryInterface(riid, ppv);
        obj->Release();
        return hr;
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override
    {
        if (lock)
            InterlockedIncrement(&g_locks);
        else
            InterlockedDecrement(&g_locks);
        return S_OK;
    }

private:
    ~CFactory() = default;
    LONG m_ref = 1;
};

}  // namespace

// 供窗口过程回指（单实例）—— 必须在匿名 namespace 外面才有外部链接
COrbiSwAddin* g_self = nullptr;

// ------------------------------------------------------------------ 导出

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv)
{
    if (!ppv)
        return E_POINTER;
    *ppv = nullptr;

    if (rclsid != CLSID_OrbiSwAddin)
        return CLASS_E_CLASSNOTAVAILABLE;

    auto* f = new (std::nothrow) CFactory();
    if (!f)
        return E_OUTOFMEMORY;

    const HRESULT hr = f->QueryInterface(riid, ppv);
    f->Release();
    return hr;
}

STDAPI DllCanUnloadNow()
{
    return (g_locks == 0 && _AtlModule.GetLockCount() == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer()
{
    const std::wstring dll = modulePath();
    if (dll.empty())
        return E_FAIL;

    setString(HKEY_LOCAL_MACHINE, kSubKeyClsid, nullptr, L"Orbi 3D Mouse");
    setString(HKEY_LOCAL_MACHINE, kSubKeyInproc, nullptr, dll.c_str());
    setString(HKEY_LOCAL_MACHINE, kSubKeyInproc, L"ThreadingModel", L"Apartment");

    setString(HKEY_LOCAL_MACHINE, kSubKeyProgId,   nullptr, kProgId);
    setString(HKEY_LOCAL_MACHINE, kSubKeyProgIdVI, nullptr, kProgIdVI);
    createKey(HKEY_LOCAL_MACHINE, kSubKeyProgram);
    setString(HKEY_LOCAL_MACHINE, kProgIdKey,   nullptr, kClsidStr);
    setString(HKEY_LOCAL_MACHINE, kProgIdVIKey, nullptr, kClsidStr);

    // 指向 swpublished 的类型库（已经注册过）
    setString(HKEY_LOCAL_MACHINE, kSubKeyTypeLib, nullptr,
              L"{C71C31CD-898C-11D4-AEF6-00C04F603FAF}");

    setDword(HKEY_LOCAL_MACHINE, kSubKeyAddin, nullptr, 1);
    setString(HKEY_LOCAL_MACHINE, kSubKeyAddin, L"Title",       L"Orbi 3D Mouse");
    setString(HKEY_LOCAL_MACHINE, kSubKeyAddin, L"Description", L"Orbi \u7a7a\u95f4\u9f20\u6807\u9002\u914d");
    setDword(HKEY_LOCAL_MACHINE, kSubKeyAddin, L"DesktopAddinType", 2);
    setDword(HKEY_LOCAL_MACHINE, kSubKeyAddin, L"3DExperienceAddinType", 2);

    setDword(HKEY_CURRENT_USER, kSubKeyStartup, nullptr, 1);

    return S_OK;
}

STDAPI DllUnregisterServer()
{
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kSubKeyInproc);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kSubKeyClsid);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kSubKeyAddin);
    RegDeleteTreeW(HKEY_CURRENT_USER,  kSubKeyStartup);
    return S_OK;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = inst;
        DisableThreadLibraryCalls(inst);
    }
    // 刻意不调用 _AtlModule.DllMain：那会改进程级状态，影响同进程的 Design Checker
    return TRUE;
}
