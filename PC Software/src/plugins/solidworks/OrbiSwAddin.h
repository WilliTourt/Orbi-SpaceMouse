#pragma once

#include <windows.h>
#include <oleauto.h>
#include <unknwn.h>

#include "shared/OrbiSharedState.h"

// ------------------------------------------------------------------
//  Identifiers
// ------------------------------------------------------------------

// 我们自己的 add-in CLSID（跟 3Dconnexion 的 {7B9E5423-...} 互不干扰）
extern const CLSID CLSID_OrbiSwAddin;

// SolidWorks 的 ISwAddin 接口 IID（从 TDxSW64.dll 的符号里扒出来的，
// 是 SolidWorks SDK 公开的 SWPublished 类型库成员）
extern const IID IID_ISwAddin;

// 模块名 / 显示名
#define ORBI_SW_NAME  L"Orbi 3D Mouse"
#define ORBI_SW_DESC  L"Orbi \u7a7a\u95f4\u9f20\u6807\u9002\u914d"

// ------------------------------------------------------------------
//  ISwAddin
//
//  SolidWorks 的 add-in 入口。它从 IDispatch 派生（dual interface），
//  SolidWorks 用 IDispatch::Invoke 调这两个方法，DISPID 1 和 2。
// ------------------------------------------------------------------
struct ISwAddin : public IDispatch
{
    virtual HRESULT STDMETHODCALLTYPE ConnectToSW(IDispatch* pSw, long cookie) = 0;
    virtual HRESULT STDMETHODCALLTYPE DisconnectFromSW() = 0;
};

// ------------------------------------------------------------------
//  插件本体
// ------------------------------------------------------------------
class COrbiSwAddin : public ISwAddin
{
public:
    COrbiSwAddin();

    // ---- IUnknown ----
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
    ULONG   STDMETHODCALLTYPE AddRef() override;
    ULONG   STDMETHODCALLTYPE Release() override;

    // ---- IDispatch ----
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* pctinfo) override;
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT iTInfo, LCID lcid, ITypeInfo** ppTInfo) override;
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID riid, LPOLESTR* rgszNames,
                                            UINT cNames, LCID lcid, DISPID* rgDispId) override;
    HRESULT STDMETHODCALLTYPE Invoke(DISPID dispIdMember, REFIID riid, LCID lcid,
                                     WORD wFlags, DISPPARAMS* pDispParams,
                                     VARIANT* pVarResult, EXCEPINFO* pExcepInfo,
                                     UINT* puArgErr) override;

    // ---- ISwAddin ----
    HRESULT STDMETHODCALLTYPE ConnectToSW(IDispatch* pSw, long cookie) override;
    HRESULT STDMETHODCALLTYPE DisconnectFromSW() override;

    // 供窗口过程调用
    void tick();

    // ---- 诊断桩 ----
    // TDxSW64 的 vtable 在 [9] 之后仍然全是函数指针，我们的对象在那里是数据。
    // 补上这些桩，看 SolidWorks 是否会调用（说明它期望某个 vtable 接口）。
    virtual HRESULT STDMETHODCALLTYPE Probe9();
    virtual HRESULT STDMETHODCALLTYPE Probe10();
    virtual HRESULT STDMETHODCALLTYPE Probe11();
    virtual HRESULT STDMETHODCALLTYPE Probe12();
    virtual HRESULT STDMETHODCALLTYPE Probe13();
    virtual HRESULT STDMETHODCALLTYPE Probe14();
    virtual HRESULT STDMETHODCALLTYPE Probe15();

private:
    ~COrbiSwAddin();

    // 用 IDispatch 调 SolidWorks API，全部走 late binding，不需要 #import 类型库
    IDispatch* getPropertyDispatch(IDispatch* obj, const wchar_t* name);
    HRESULT    callMethod(IDispatch* obj, const wchar_t* name,
                          int argc, VARIANT* args);

    // 取当前激活文档的视图（IModelView*）
    IDispatch* acquireActiveView();

    // 读共享内存并驱动视图
    void updateViewFromDevice();
    void updateStatusText();

    HWND    findMainWindow();

    // 懒加载 sldworks.tlb，用于提供 ISwAddin 的 ITypeInfo
    ITypeLib*  typeLib();
    ITypeInfo* addinTypeInfo();

    static LRESULT CALLBACK wndProcStatic(HWND, UINT, WPARAM, LPARAM);

private:
    LONG  m_ref    = 1;
    bool  m_inited = false;

    IDispatch* m_sw    = nullptr;   // ISldWorks
    long       m_cookie = 0;

    HWND    m_hwnd    = nullptr;
    WNDPROC m_oldProc = nullptr;
    UINT_PTR m_timerId = 0;

    orbi::core::SharedStateReader m_shared;
    uint32_t m_lastSeq = 0;
    bool     m_linkWarned = false;

    // 缓存的 DISPID（避免每次 GetIDsOfNames，那是字符串查找，很慢）
    DISPID m_dispActiveDoc2  = 0;
    DISPID m_dispActiveView  = 0;
    DISPID m_dispRotation3D  = 0;
    DISPID m_dispTranslateBy = 0;
    DISPID m_dispZoomByFact  = 0;

    // 视图缓存（文档切换时失效）
    IDispatch* m_view      = nullptr;
    uint32_t   m_viewSeqBias = 0;

    // 类型信息
    ITypeLib*  m_tlb      = nullptr;
    ITypeInfo* m_typeInfo = nullptr;
};
