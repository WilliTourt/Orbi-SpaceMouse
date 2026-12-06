// libid.cpp —— 打印任意 TLB 的 LIBID / 版本 / 库名

#include <windows.h>
#include <oleauto.h>
#include <stdio.h>

int main(int argc, char** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    const wchar_t* path = L"D:\\SolidWorks 2026\\SOLIDWORKS\\swpublished.tlb";
    if (argc > 1) {
        static wchar_t wbuf[MAX_PATH];
        MultiByteToWideChar(CP_ACP, 0, argv[1], -1, wbuf, MAX_PATH);
        path = wbuf;
    }

    ITypeLib* lib = nullptr;
    HRESULT hr = LoadTypeLibEx(path, REGKIND_NONE, &lib);
    if (FAILED(hr) || !lib) {
        printf("[x] 加载失败: 0x%08X\n", unsigned(hr));
        return 1;
    }

    TLIBATTR* a = nullptr;
    if (SUCCEEDED(lib->GetLibAttr(&a)) && a) {
        BSTR name = nullptr;
        lib->GetDocumentation(-1, &name, nullptr, nullptr, nullptr);

        printf("LIBID  {%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}\n",
               a->guid.Data1, a->guid.Data2, a->guid.Data3,
               a->guid.Data4[0], a->guid.Data4[1], a->guid.Data4[2], a->guid.Data4[3],
               a->guid.Data4[4], a->guid.Data4[5], a->guid.Data4[6], a->guid.Data4[7]);
        printf("版本   %u.%u\n", a->wMajorVerNum, a->wMinorVerNum);
        printf("库名   %ls\n", name ? name : L"(null)");
        printf("syskind %u\n", unsigned(a->syskind));

        if (name) SysFreeString(name);
        lib->ReleaseTLibAttr(a);
    }

    lib->Release();
    CoUninitialize();
    return 0;
}
