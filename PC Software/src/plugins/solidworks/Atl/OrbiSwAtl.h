#pragma once

#include <atlbase.h>
#include <atlcom.h>
#include <chrono>

#include "shared/OrbiSharedState.h"

extern const CLSID CLSID_OrbiSwAddin;
extern const IID IID_ISwAddin;

// SOLIDWORKS uses the IUnknown vtable for these two entry points.
struct __declspec(uuid("DA306A0D-EAC5-4406-8610-B1DA805D9270")) ISwAddin : public IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE ConnectToSW(IDispatch* app, long cookie,
                                                  VARIANT_BOOL* connected) = 0;
    virtual HRESULT STDMETHODCALLTYPE DisconnectFromSW(VARIANT_BOOL* disconnected) = 0;
};

class ATL_NO_VTABLE COrbiSwAddin :
    public CComObjectRootEx<CComSingleThreadModel>,
    public CComCoClass<COrbiSwAddin, &CLSID_OrbiSwAddin>,
    public ISwAddin
{
public:
    ~COrbiSwAddin();

    DECLARE_NO_REGISTRY()
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(COrbiSwAddin)
        COM_INTERFACE_ENTRY_IID(IID_ISwAddin, ISwAddin)
    END_COM_MAP()

    STDMETHOD(ConnectToSW)(IDispatch* app, long cookie, VARIANT_BOOL* connected);
    STDMETHOD(DisconnectFromSW)(VARIANT_BOOL* disconnected);
private:
    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void updateView();
    void disconnect();

    CComPtr<IDispatch> m_app;
    orbi::core::SharedStateReader m_shared;
    HWND m_timerWindow = nullptr;
    ATOM m_windowClass = 0;
    uint32_t m_lastSeq = 0;
    std::chrono::steady_clock::time_point m_lastUpdate{};
    std::chrono::steady_clock::time_point m_lastInput{};
    std::chrono::steady_clock::time_point m_lastMotion{};
    std::chrono::steady_clock::time_point m_statsStart{};
    unsigned m_motionFrames = 0;
    double m_maxFrameGapMs = 0;
    double m_maxApiTimeMs = 0;
    ULONGLONG m_nextOpenAttempt = 0;
    bool m_updating = false;
    double m_smoothedDt = 0.0;
    CComPtr<IDispatch> m_cachedDoc;
    CComPtr<IDispatch> m_cachedView;
    DISPID m_graphicsUpdate = DISPID_UNKNOWN;
    DISPID m_graphicsRedraw = DISPID_UNKNOWN;
    ULONGLONG m_lastDocCheck = 0;
    int  m_traceTick = 0;
    int  m_callsThisTick = 0;
    bool m_motionLogged = false;
    ULONGLONG m_nextErrorLog = 0;
};
