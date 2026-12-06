// tlbdump.cpp —— 把 sldworks.tlb 里的接口 IID 和名字导出来
//
// 用法:
//   tlbdump.exe                      列出所有接口
//   tlbdump.exe <GUID> [<GUID> ...]  只查这几个

#include <windows.h>
#include <oleauto.h>
#include <stdio.h>
#include <string>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

static const GUID kLibIdSldWorks =
    { 0x83A33D31, 0x27C5, 0x11CE, { 0xBF, 0xD4, 0x00, 0x40, 0x05, 0x13, 0xBB, 0x57 } };

static bool parseGuid(const char* s, GUID& g)
{
    // 接受 {XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX} 或去掉花括号
    if (!s)
        return false;
    const char* p = s;
    if (*p == '{')
        ++p;

    unsigned long d1 = 0;
    unsigned int d2 = 0, d3 = 0;
    unsigned int b[8] = {};
    if (sscanf_s(p, "%8lX-%4X-%4X-%2X%2X-%2X%2X%2X%2X%2X%2X",
                 &d1, &d2, &d3,
                 &b[0], &b[1], &b[2], &b[3], &b[4], &b[5], &b[6], &b[7]) != 11)
        return false;

    g.Data1 = d1;
    g.Data2 = (WORD)d2;
    g.Data3 = (WORD)d3;
    for (int i = 0; i < 8; ++i)
        g.Data4[i] = (BYTE)b[i];
    return true;
}

static ITypeLib* loadSldWorksLib()
{
    // ① 直接路径
    static const wchar_t* kPaths[] = {
        L"D:\\SolidWorks 2026\\SOLIDWORKS\\sldworks.tlb",
        L"D:\\SolidWorks 2025\\SOLIDWORKS\\sldworks.tlb",
        L"C:\\Program Files\\SOLIDWORKS Corp\\SOLIDWORKS\\sldworks.tlb",
    };
    for (const wchar_t* p : kPaths) {
        if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES)
            continue;
        ITypeLib* lib = nullptr;
        if (SUCCEEDED(LoadTypeLibEx(p, REGKIND_NONE, &lib)) && lib)
            return lib;
    }

    // ② 注册表，按版本试
    static const WORD kVers[] = { 22, 21, 20, 19, 18, 17, 16, 15, 1 };
    for (WORD v : kVers) {
        ITypeLib* lib = nullptr;
        if (SUCCEEDED(LoadRegTypeLib(kLibIdSldWorks, v, 0, LOCALE_USER_DEFAULT, &lib)) && lib)
            return lib;
    }
    return nullptr;
}

int main(int argc, char** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    // 第一个参数可以是 .tlb 路径；否则默认加载 sldworks.tlb
    ITypeLib* lib = nullptr;
    int argStart = 1;

    if (argc > 1) {
        const char* a = argv[1];
        const size_t n = strlen(a);
        if (n > 4 &&
            (_stricmp(a + n - 4, ".tlb") == 0 || _stricmp(a + n - 3, ".olb") == 0)) {
            int wlen = MultiByteToWideChar(CP_ACP, 0, a, -1, nullptr, 0);
            std::wstring w(size_t(wlen - 1), L'\0');
            MultiByteToWideChar(CP_ACP, 0, a, -1, w.data(), wlen);
            if (FAILED(LoadTypeLibEx(w.c_str(), REGKIND_NONE, &lib)) || !lib) {
                printf("[x] 无法加载: %s\n", a);
                return 1;
            }
            printf("[ok] 已加载 %s\n", a);
            argStart = 2;
        }
    }

    if (!lib) {
        lib = loadSldWorksLib();
        if (!lib) {
            printf("[x] 无法加载 sldworks 类型库\n");
            return 1;
        }
        printf("[ok] 已加载 sldworks 类型库\n");
    }

    // 查询模式
    GUID wanted[8];
    int nWanted = 0;
    for (int i = argStart; i < argc && nWanted < 8; ++i) {
        if (parseGuid(argv[i], wanted[nWanted]))
            ++nWanted;
        else
            printf("[!] 无法解析 GUID: %s\n", argv[i]);
    }

    const UINT total = lib->GetTypeInfoCount();
    printf("类型库共 %u 个类型\n", total);
    printf("----------------------------------------------------------------------\n");

    for (UINT i = 0; i < total; ++i) {
        ITypeInfo* ti = nullptr;
        if (FAILED(lib->GetTypeInfo(i, &ti)) || !ti)
            continue;

        TYPEATTR* ta = nullptr;
        if (FAILED(ti->GetTypeAttr(&ta)) || !ta) {
            ti->Release();
            continue;
        }

        BSTR name = nullptr;
        lib->GetDocumentation(i, &name, nullptr, nullptr, nullptr);

        const bool match = (nWanted == 0) ||
            [&] {
                for (int k = 0; k < nWanted; ++k)
                    if (IsEqualGUID(ta->guid, wanted[k]))
                        return true;
                return false;
            }();

        if (match) {
            printf("%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X  %ls  (kind=%u, funcs=%u)\n",
                   ta->guid.Data1, ta->guid.Data2, ta->guid.Data3,
                   ta->guid.Data4[0], ta->guid.Data4[1],
                   ta->guid.Data4[2], ta->guid.Data4[3],
                   ta->guid.Data4[4], ta->guid.Data4[5],
                   ta->guid.Data4[6], ta->guid.Data4[7],
                   name ? name : L"(no name)",
                   unsigned(ta->typekind), unsigned(ta->cFuncs));

            // 顺便把它自己两个方法的 DISPID 打出来（如果是我们要找的接口）
            if (ta->typekind == TKIND_INTERFACE || ta->typekind == TKIND_DISPATCH) {
                for (WORD f = 0; f < ta->cFuncs; ++f) {
                    FUNCDESC* fd = nullptr;
                    if (FAILED(ti->GetFuncDesc(f, &fd)) || !fd)
                        continue;
                    BSTR fn = nullptr;
                    ti->GetDocumentation(fd->memid, &fn, nullptr, nullptr, nullptr);
                    printf("      memid=%ld  %ls\n", fd->memid, fn ? fn : L"");
                    if (fn) SysFreeString(fn);
                    ti->ReleaseFuncDesc(fd);
                }
            }
        }

        if (name) SysFreeString(name);
        ti->ReleaseTypeAttr(ta);
        ti->Release();
    }

    if (nWanted > 0) {
        // 没匹配上的也提一下
        for (int k = 0; k < nWanted; ++k) {
            bool found = false;
            for (UINT i = 0; i < total && !found; ++i) {
                ITypeInfo* ti = nullptr;
                if (FAILED(lib->GetTypeInfo(i, &ti)) || !ti)
                    continue;
                TYPEATTR* ta = nullptr;
                if (SUCCEEDED(ti->GetTypeAttr(&ta)) && ta) {
                    if (IsEqualGUID(ta->guid, wanted[k]))
                        found = true;
                    ti->ReleaseTypeAttr(ta);
                }
                ti->Release();
            }
            if (!found) {
                printf("\n[!] 这个 GUID 不在 sldworks.tlb 里：\n    %08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X\n",
                       wanted[k].Data1, wanted[k].Data2, wanted[k].Data3,
                       wanted[k].Data4[0], wanted[k].Data4[1],
                       wanted[k].Data4[2], wanted[k].Data4[3],
                       wanted[k].Data4[4], wanted[k].Data4[5],
                       wanted[k].Data4[6], wanted[k].Data4[7]);
            }
        }
    }

    lib->Release();
    CoUninitialize();
    return 0;
}
