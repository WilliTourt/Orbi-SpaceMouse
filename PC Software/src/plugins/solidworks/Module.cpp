// Orbi-SolidWorks.dll 的模块入口、类厂、注册/反注册。
//
// 注册表结构与 3Dconnexion 完全并行，互不覆盖：
//   HKLM\SOFTWARE\SolidWorks\Addins\{我们的GUID}      ← SolidWorks 扫这里
//   HKCU\Software\SolidWorks\AddInsStartup\{我们的GUID}=1
//   HKCR\CLSID\{我们的GUID}\InprocServer32             ← COM 找 DLL 路径
//
// 用法：regsvr32 Orbi-SolidWorks.dll   （管理员）

#include "OrbiSwAddin.h"

#include <olectl.h>

#include <new>
#include <string>

// {7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}
const CLSID CLSID_OrbiSwAddin =
    { 0x7E4F2A91, 0x3B5C, 0x4D8E, { 0x9A, 0x1F, 0x6C, 0x2D, 0x8B, 0x0E, 0x5F, 0x37 } };

// SolidWorks SWPublished 类型库里的 ISwAddin
// {DA306A0D-EAC5-4406-8610-B1DA805D9270}
const IID IID_ISwAddin =
    { 0xDA306A0D, 0xEAC5, 0x4406, { 0x86, 0x10, 0xB1, 0xDA, 0x80, 0x5D, 0x92, 0x70 } };

namespace {

const wchar_t* kSubKeyAddin     = L"SOFTWARE\\SolidWorks\\Addins\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}";
const wchar_t* kSubKeyStartup   = L"Software\\SolidWorks\\AddInsStartup\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}";
const wchar_t* kSubKeyClsid     = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}";
const wchar_t* kSubKeyInproc    = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}\\InprocServer32";
const wchar_t* kSubKeyProgId    = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}\\ProgID";
const wchar_t* kSubKeyProgIdVI  = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}\\VersionIndependentProgID";
const wchar_t* kSubKeyProgram   = L"SOFTWARE\\Classes\\CLSID\\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}\\Programmable";
const wchar_t* kProgId          = L"Orbi.SwAddin.1";
const wchar_t* kProgIdVI        = L"Orbi.SwAddin";
const wchar_t* kProgIdKey       = L"SOFTWARE\\Classes\\Orbi.SwAddin.1\\CLSID";
const wchar_t* kProgIdVIKey     = L"SOFTWARE\\Classes\\Orbi.SwAddin\\CLSID";
const wchar_t* kClsidStr        = L"{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}";

HMODULE     g_module  = nullptr;
long        g_locks   = 0;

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

void deleteTree(HKEY root, const wchar_t* sub)
{
    RegDeleteTreeW(root, sub);
}

// ------------------------------------------------------------------ 类厂

class CFactory : public IClassFactory
{
public:
    // IUnknown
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

    // IClassFactory
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override
    {
        if (ppv)
            *ppv = nullptr;
        if (outer)
            return CLASS_E_NOAGGREGATION;

        auto* obj = new (std::nothrow) COrbiSwAddin();
        if (!obj)
            return E_OUTOFMEMORY;

        const HRESULT hr = obj->QueryInterface(riid, ppv);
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
    return (g_locks == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer()
{
    const std::wstring dll = modulePath();
    if (dll.empty())
        return E_FAIL;

    // ① COM 组件注册（HKLM，需要管理员）
    bool ok = true;
    ok &= setString(HKEY_LOCAL_MACHINE, kSubKeyClsid, nullptr, ORBI_SW_NAME);
    ok &= setString(HKEY_LOCAL_MACHINE, kSubKeyInproc, nullptr, dll.c_str());
    ok &= setString(HKEY_LOCAL_MACHINE, kSubKeyInproc, L"ThreadingModel", L"Apartment");

    // ①b 照 3Dconnexion 补齐 ProgID / VersionIndependentProgID / Programmable
    setString(HKEY_LOCAL_MACHINE, kSubKeyProgId,   nullptr, kProgId);
    setString(HKEY_LOCAL_MACHINE, kSubKeyProgIdVI, nullptr, kProgIdVI);
    createKey(HKEY_LOCAL_MACHINE, kSubKeyProgram);
    setString(HKEY_LOCAL_MACHINE, kProgIdKey,   nullptr, kClsidStr);
    setString(HKEY_LOCAL_MACHINE, kProgIdVIKey, nullptr, kClsidStr);

    // ② SolidWorks add-in 列表（HKLM）
    ok &= setDword(HKEY_LOCAL_MACHINE, kSubKeyAddin, nullptr, 1);
    ok &= setString(HKEY_LOCAL_MACHINE, kSubKeyAddin, L"Title",       ORBI_SW_NAME);
    ok &= setString(HKEY_LOCAL_MACHINE, kSubKeyAddin, L"Description", ORBI_SW_DESC);
    // 与 3Dconnexion 保持一致：两种 add-in 类型都填 2
    ok &= setDword(HKEY_LOCAL_MACHINE, kSubKeyAddin, L"DesktopAddinType", 2);
    ok &= setDword(HKEY_LOCAL_MACHINE, kSubKeyAddin, L"3DExperienceAddinType", 2);

    // ③ 当前用户的启动项（HKCU，不需要管理员）
    setDword(HKEY_CURRENT_USER, kSubKeyStartup, nullptr, 1);

    return ok ? S_OK : (HRESULT)SELFREG_E_CLASS;
}

STDAPI DllUnregisterServer()
{
    deleteTree(HKEY_LOCAL_MACHINE, kSubKeyInproc);
    deleteTree(HKEY_LOCAL_MACHINE, kSubKeyClsid);
    deleteTree(HKEY_LOCAL_MACHINE, kSubKeyAddin);
    deleteTree(HKEY_CURRENT_USER,  kSubKeyStartup);
    return S_OK;
}

// ------------------------------------------------------------------ DllMain

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    switch (reason) {
        case DLL_PROCESS_ATTACH:
            g_module = inst;
            DisableThreadLibraryCalls(inst);
            break;

        case DLL_PROCESS_DETACH:
            break;

        default:
            break;
    }
    return TRUE;
}
