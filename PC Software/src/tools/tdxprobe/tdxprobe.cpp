// ============================================================================
//  tdxprobe —— TDxInput 替身的验收工具
//
//  两件事：
//    1) 不依赖注册表，直接加载 DLL，验证 8 个 CoClass 和接口布局是不是对的
//    2) 走 CoCreateInstance，验证「系统里那个入口被我们顶替了」这件事生效了
//
//  用法：
//    OrbiTdxProbe              两种模式都跑
//    OrbiTdxProbe direct       只跑模式 1
//    OrbiTdxProbe registered   只跑模式 2
//    OrbiTdxProbe watch        模式 1 + 连续采样 3 秒（看数值是否在变）
// ============================================================================

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "TdxShim.h"

using namespace orbi::tdx;

namespace {

const char* hrName(HRESULT hr)
{
    switch (hr) {
    case S_OK: return "S_OK";
    case S_FALSE: return "S_FALSE";
    case E_NOTIMPL: return "E_NOTIMPL";
    case E_NOINTERFACE: return "E_NOINTERFACE";
    case E_POINTER: return "E_POINTER";
    case E_OUTOFMEMORY: return "E_OUTOFMEMORY";
    case CLASS_E_CLASSNOTAVAILABLE: return "CLASS_E_CLASSNOTAVAILABLE";
    case CLASS_E_NOAGGREGATION: return "CLASS_E_NOAGGREGATION";
    case REGDB_E_CLASSNOTREG: return "REGDB_E_CLASSNOTREG";
    case CO_E_CLASSSTRING: return "CO_E_CLASSSTRING";
    case RPC_E_WRONG_THREAD: return "RPC_E_WRONG_THREAD";
    case RPC_E_DISCONNECTED: return "RPC_E_DISCONNECTED";
    default: break;
    }
    static char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%08lX", static_cast<unsigned long>(hr));
    return buf;
}

// 宽转窄（UTF-8），给 printf 用
std::string narrow(const wchar_t* w)
{
    if (!w || !*w)
        return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1)
        return {};
    std::string s(size_t(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

void line()
{
    std::printf("--------------------------------------------------------------\n");
}

// 把一个设备对象从头到尾摸一遍
void inspect(ISimpleDevice* dev)
{
    HRESULT hr = dev->Connect();
    std::printf("  Connect()            %s\n", hrName(hr));

    VARIANT_BOOL connected = VARIANT_FALSE;
    hr = dev->get_IsConnected(&connected);
    std::printf("  IsConnected          %s -> %s\n", hrName(hr),
                connected == VARIANT_TRUE ? "TRUE" : "FALSE");

    long type = 0;
    hr = dev->get_Type(&type);
    std::printf("  Type                 %s -> %ld\n", hrName(hr), type);

    ISensor* sensor = nullptr;
    hr = dev->get_Sensor(&sensor);
    std::printf("  Sensor               %s\n", hrName(hr));
    if (sensor) {
        IVector3D* t = nullptr;
        if (SUCCEEDED(sensor->get_Translation(&t)) && t) {
            double x = 0, y = 0, z = 0;
            t->get_X(&x);
            t->get_Y(&y);
            t->get_Z(&z);
            std::printf("    Translation        X=%+8.4f Y=%+8.4f Z=%+8.4f\n", x, y, z);
            t->Release();
        } else {
            std::printf("    Translation        取不到\n");
        }

        IAngleAxis* r = nullptr;
        if (SUCCEEDED(sensor->get_Rotation(&r)) && r) {
            double ax = 0, ay = 0, az = 0, ang = 0;
            r->get_X(&ax);
            r->get_Y(&ay);
            r->get_Z(&az);
            r->get_Angle(&ang);
            std::printf("    Rotation           axis=(%+6.3f %+6.3f %+6.3f) angle=%+8.4f\n", ax, ay, az,
                        ang);
            r->Release();
        } else {
            std::printf("    Rotation           取不到\n");
        }

        double period = 0;
        if (SUCCEEDED(sensor->get_Period(&period)))
            std::printf("    Period             %.6f s (%.1f Hz)\n", period,
                        period > 1e-9 ? 1.0 / period : 0.0);

        IDispatch* back = nullptr;
        if (SUCCEEDED(sensor->get_Device(&back))) {
            std::printf("    Device 回指         %s\n", back ? "有" : "空");
            if (back)
                back->Release();
        }
        sensor->Release();
    }

    IKeyboard* kb = nullptr;
    hr = dev->get_Keyboard(&kb);
    std::printf("  Keyboard             %s\n", hrName(hr));
    if (kb) {
        long keys = 0;
        long prog = 0;
        kb->get_Keys(&keys);
        kb->get_ProgrammableKeys(&prog);
        std::printf("    Keys=%ld Programmable=%ld\n", keys, prog);
        for (long i = 0; i < keys; ++i) {
            BSTR  label = nullptr;
            VARIANT_BOOL down = VARIANT_FALSE;
            kb->GetKeyLabel(i, &label);
            kb->IsKeyDown(i, &down);
            const std::string lb = narrow(label);
            std::printf("    [%ld] %-10s down=%s\n", i, lb.c_str(), down == VARIANT_TRUE ? "yes" : "no");
            if (label)
                SysFreeString(label);
        }
        kb->Release();
    }
}

// 模式 1：绕过注册表，直接和 DLL 说话
int runDirect(bool watch)
{
    line();
    std::printf("[1] 直接加载 DLL（不经过注册表）\n");

    wchar_t dir[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, dir, MAX_PATH);
    wchar_t* slash = wcsrchr(dir, L'\\');
    if (slash)
        *(slash + 1) = L'\0';
    wcscat_s(dir, MAX_PATH, L"OrbiTdxInput.dll");

    HMODULE mod = LoadLibraryW(dir);
    if (!mod) {
        std::printf("  加载失败：%s (err=%lu)\n", narrow(dir).c_str(), GetLastError());
        return 1;
    }
    std::printf("  DLL                  %s\n", narrow(dir).c_str());

    using GetClassObjectFn = HRESULT(__stdcall*)(REFCLSID, REFIID, void**);
    auto getClassObject =
        reinterpret_cast<GetClassObjectFn>(GetProcAddress(mod, "DllGetClassObject"));
    if (!getClassObject) {
        std::printf("  找不到 DllGetClassObject\n");
        FreeLibrary(mod);
        return 1;
    }

    struct Case
    {
        const CLSID* clsid;
        const IID*   iid;
        const char*  name;
    };
    const Case cases[] = {
        {&CLSID_Device, &IID_ISimpleDevice, "Device / ISimpleDevice"},
        {&CLSID_Sensor, &IID_ISensor, "Sensor / ISensor"},
        {&CLSID_Keyboard, &IID_IKeyboard, "Keyboard / IKeyboard"},
        {&CLSID_Vector3D, &IID_IVector3D, "Vector3D / IVector3D"},
        {&CLSID_AngleAxis, &IID_IAngleAxis, "AngleAxis / IAngleAxis"},
        {&CLSID_TDxInfo, &IID_ITDxInfo, "TDxInfo / ITDxInfo"},
    };

    int okCount = 0;
    for (const auto& c : cases) {
        IClassFactory* factory = nullptr;
        HRESULT hr =
            getClassObject(*c.clsid, __uuidof(IClassFactory), reinterpret_cast<void**>(&factory));
        if (FAILED(hr) || !factory) {
            std::printf("  %-28s 类厂失败 %s\n", c.name, hrName(hr));
            continue;
        }

        void* obj = nullptr;
        hr = factory->CreateInstance(nullptr, *c.iid, &obj);
        factory->Release();
        std::printf("  %-28s %s\n", c.name, hrName(hr));
        if (SUCCEEDED(hr) && obj) {
            ++okCount;
            if (IsEqualIID(*c.iid, IID_ISimpleDevice))
                inspect(static_cast<ISimpleDevice*>(obj));
            static_cast<IUnknown*>(obj)->Release();
        }
    }

    std::printf("  -> %d/%zu 个 CoClass 可创建\n", okCount, sizeof(cases) / sizeof(cases[0]));

    if (watch) {
        line();
        std::printf("[1b] 连续采样 3 秒（数值应随设备动作变化）\n");

        IClassFactory* factory = nullptr;
        if (SUCCEEDED(getClassObject(CLSID_Sensor, __uuidof(IClassFactory),
                                     reinterpret_cast<void**>(&factory))) &&
            factory) {
            ISensor* sensor = nullptr;
            if (SUCCEEDED(factory->CreateInstance(nullptr, IID_ISensor,
                                                  reinterpret_cast<void**>(&sensor))) &&
                sensor) {
                for (int i = 0; i < 30; ++i) {
                    IVector3D* t = nullptr;
                    IAngleAxis* r = nullptr;
                    double x = 0, y = 0, z = 0, ang = 0;
                    if (SUCCEEDED(sensor->get_Translation(&t)) && t) {
                        t->get_X(&x);
                        t->get_Y(&y);
                        t->get_Z(&z);
                        t->Release();
                    }
                    if (SUCCEEDED(sensor->get_Rotation(&r)) && r) {
                        r->get_Angle(&ang);
                        r->Release();
                    }
                    std::printf("   %02d  T(%+7.4f %+7.4f %+7.4f)  |rot|=%+7.4f\n", i, x, y, z, ang);
                    Sleep(100);
                }
                sensor->Release();
            }
            factory->Release();
        }
    }

    FreeLibrary(mod);
    return okCount == static_cast<int>(sizeof(cases) / sizeof(cases[0])) ? 0 : 1;
}

// 模式 2：走系统注册表，验证顶替是否生效
int runRegistered()
{
    line();
    std::printf("[2] 通过 CoCreateInstance（验证系统里的入口指向我们）\n");

    ISimpleDevice* dev = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_Device, nullptr, CLSCTX_INPROC_SERVER, IID_ISimpleDevice,
                                  reinterpret_cast<void**>(&dev));
    std::printf("  CoCreateInstance(Device)  %s\n", hrName(hr));
    if (FAILED(hr) || !dev) {
        std::printf("  -> 这个 CLSID 现在还不是我们。先跑 register-tdx.cmd 再试\n");
        return 1;
    }

    // 看看到底是哪个 DLL 被装进来了
    HMODULE mod = GetModuleHandleW(L"OrbiTdxInput.dll");
    if (mod) {
        wchar_t modPath[MAX_PATH] = {};
        GetModuleFileNameW(mod, modPath, MAX_PATH);
        std::printf("  实际加载的模块        %s\n", narrow(modPath).c_str());
    } else {
        std::printf("  实际加载的模块        不是我们（还是原来的实现）\n");
    }

    inspect(dev);
    dev->Release();
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    SetConsoleOutputCP(CP_UTF8);

    bool direct     = true;
    bool registered = true;
    bool watch      = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "direct") == 0) {
            registered = false;
        } else if (std::strcmp(argv[i], "registered") == 0) {
            direct = false;
        } else if (std::strcmp(argv[i], "watch") == 0) {
            watch = true;
        }
    }

    std::printf("Orbi TDxInput 替身验收\n");

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
        std::printf("  CoInitializeEx 返回 %s（继续）\n", hrName(hr));

    int rc = 0;
    if (direct)
        rc |= runDirect(watch);
    if (registered)
        rc |= runRegistered();

    line();
    std::printf("完成。退出码 %d（0 = 全部通过）\n", rc);

    CoUninitialize();
    return rc;
}
