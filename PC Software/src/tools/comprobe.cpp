// comprobe.cpp —— COM 对象探针
//
// 用途:
//   1. 创建指定 CLSID 的实例，dump 它的 vtable 前 16 项
//   2. 可选：直接调 vtable[7]（ISwAddin 的 ConnectToSW 应该在偏移 56 = 7*8）
//
// 用法:
//   comprobe.exe {CLSID}            只 dump
//   comprobe.exe {CLSID} call       顺带调一次 vtable[7]

#include <windows.h>
#include <oleauto.h>
#include <stdio.h>
#include <string.h>

#pragma comment(lib, "ole32.lib")

static bool parseGuid(const char* s, GUID& g)
{
    if (!s) return false;
    const char* p = (*s == '{') ? s + 1 : s;
    unsigned long d1 = 0;
    unsigned int d2 = 0, d3 = 0, b[8] = {};
    if (sscanf_s(p, "%8lX-%4X-%4X-%2X%2X-%2X%2X%2X%2X%2X%2X",
                 &d1, &d2, &d3, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5], &b[6], &b[7]) != 11)
        return false;
    g.Data1 = d1; g.Data2 = (WORD)d2; g.Data3 = (WORD)d3;
    for (int i = 0; i < 8; ++i) g.Data4[i] = (BYTE)b[i];
    return true;
}

int main(int argc, char** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    if (argc < 2) {
        printf("usage: comprobe.exe {CLSID} [call]\n");
        return 1;
    }

    GUID clsid{};
    if (!parseGuid(argv[1], clsid)) {
        printf("[x] bad clsid\n");
        return 1;
    }

    IUnknown* unk = nullptr;
    const HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_IUnknown, reinterpret_cast<void**>(&unk));
    printf("CoCreateInstance: hr=0x%08X  pUnk=%p\n", unsigned(hr), (void*)unk);
    if (FAILED(hr) || !unk)
        return 1;

    void** vtbl = *reinterpret_cast<void***>(unk);
    printf("vtable @ %p\n", (void*)vtbl);
    printf("idx  offset  address\n");
    for (int i = 0; i < 16; ++i) {
        printf("  [%2d] %-6d %p", i, i * 8, vtbl[i]);
        if (i == 0) printf("   <- QueryInterface");
        if (i == 1) printf("   <- AddRef");
        if (i == 2) printf("   <- Release");
        if (i == 3) printf("   <- GetTypeInfoCount");
        if (i == 4) printf("   <- GetTypeInfo");
        if (i == 5) printf("   <- GetIDsOfNames");
        if (i == 6) printf("   <- Invoke");
        if (i == 7) printf("   <- ConnectToSW / (ISwAddin#1)");
        if (i == 8) printf("   <- DisconnectFromSW / (ISwAddin#2)");
        printf("\n");
    }

    if (argc > 2 && _stricmp(argv[2], "call") == 0) {
        // 直接把 vtable[7] 当 ConnectToSW(IDispatch*, long) 调
        typedef HRESULT(STDMETHODCALLTYPE * ConnectFn)(void*, IDispatch*, long);
        auto fn = reinterpret_cast<ConnectFn>(vtbl[7]);
        printf("\n调用 vtable[7] = %p ...\n", (void*)fn);
        const HRESULT r = fn(unk, nullptr, 4242);
        printf("返回: 0x%08X\n", unsigned(r));
    }

    unk->Release();
    CoUninitialize();
    return 0;
}
