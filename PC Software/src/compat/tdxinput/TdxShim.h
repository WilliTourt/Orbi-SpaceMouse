#pragma once

// ============================================================================
//  TDxInput 兼容层 —— 接口契约
//
//  目的：让那些「本来只知道 3Dconnexion」的软件，把 Orbi 当成它们的 3D 鼠标。
//  做法：系统里那个 TDxInput 的 COM 入口被我们顶替，应用照旧调它的接口，
//        拿到的却是 Orbi 的实时数据。
//
//  下面所有 GUID 与方法顺序，都是从本机 3Dconnexion 的 TDx.TDxInput.dll
//  反射出来的实测结果，不是猜的（见 3DxWare逆向/docs/04-COM寄生虫路线.md）。
//
//  ★ 方法顺序 = vtable 顺序 = 二进制兼容性。一个都不能挪。
//    全部是 dual interface：前 7 槽是 IUnknown(3) + IDispatch(4)，
//    第 8 槽（偏移 56）才是第一个业务方法。
// ============================================================================

#include <windows.h>
#include <oaidl.h>

namespace orbi::tdx {

// ---------------------------------------------------------------- CoClass CLSID

static const CLSID CLSID_Device = {
    0x82C5AB54, 0xC92C, 0x4D52, {0xAA, 0xC5, 0x27, 0xE2, 0x5E, 0x22, 0x60, 0x4C}};

static const CLSID CLSID_Sensor = {
    0x85004B00, 0x1AA7, 0x4777, {0xB1, 0xCE, 0x84, 0x27, 0x30, 0x1B, 0x94, 0x2D}};

static const CLSID CLSID_Keyboard = {
    0x25BBE090, 0x583A, 0x4903, {0xA6, 0x1B, 0xD0, 0xEC, 0x62, 0x9A, 0xC4, 0xEC}};

static const CLSID CLSID_Vector3D = {
    0x740A7479, 0xC7C1, 0x44DA, {0x8A, 0x84, 0xB5, 0xDE, 0x63, 0xC7, 0x8B, 0x32}};

static const CLSID CLSID_AngleAxis = {
    0x512A6C3E, 0x3010, 0x401B, {0x86, 0x23, 0xE4, 0x13, 0xE2, 0xAC, 0xC1, 0x38}};

static const CLSID CLSID_TDxInfo = {
    0x1A960ECE, 0x0E57, 0x4A68, {0xB6, 0x94, 0x83, 0x73, 0x11, 0x4F, 0x1F, 0xF4}};

static const CLSID CLSID_ActionNode = {
    0x82361188, 0x13A6, 0x4A86, {0xB5, 0xA5, 0xE6, 0x9C, 0x44, 0x23, 0x4B, 0x28}};

static const CLSID CLSID_ActionImage = {
    0x80215DFA, 0x2B8E, 0x4E4E, {0xAA, 0xD5, 0xAC, 0x2B, 0xE7, 0x51, 0xB6, 0x1B}};

// ---------------------------------------------------------------- 接口 IID

static const IID IID_ISimpleDevice = {
    0xCB3BF65E, 0x0816, 0x482A, {0xBB, 0x11, 0x64, 0xAF, 0x1E, 0x83, 0x78, 0x12}};

static const IID IID_ISensor = {
    0xF3A6775E, 0x6FA1, 0x4829, {0xBF, 0x32, 0x5B, 0x04, 0x5C, 0x29, 0x07, 0x8F}};

static const IID IID_IKeyboard = {
    0xD6F968E7, 0x2993, 0x48D7, {0xAF, 0x24, 0x8B, 0x60, 0x2D, 0x92, 0x5B, 0x2C}};

static const IID IID_IVector3D = {
    0x8C2AA71D, 0x2B23, 0x43F5, {0xA6, 0xED, 0x4D, 0xF5, 0x7E, 0x9C, 0xD8, 0xD5}};

static const IID IID_IAngleAxis = {
    0x1EF2BAFF, 0x54E9, 0x4706, {0x9F, 0x61, 0x07, 0x8F, 0x71, 0x34, 0xFD, 0x35}};

static const IID IID_ITDxInfo = {
    0x00612962, 0x8FB6, 0x47B2, {0xBF, 0x98, 0x4E, 0x8C, 0x0F, 0xF5, 0xF5, 0x59}};

static const IID IID_IActionNode = {
    0xD4C8448B, 0x8C99, 0x4512, {0xB8, 0xE9, 0xCD, 0x0C, 0x3A, 0x59, 0x67, 0xBC}};

static const IID IID_IActionImage = {
    0xE1A1F616, 0xB5CB, 0x4FD9, {0xB9, 0xAF, 0x33, 0xE5, 0xF7, 0xCC, 0xDB, 0x8D}};

// ---------------------------------------------------------------- 接口声明
//
// 顺序即 vtable 顺序。dual interface 的前 7 个槽由 IDispatch 提供：
//   [0]QueryInterface [1]AddRef [2]Release
//   [3]GetTypeInfoCount [4]GetTypeInfo [5]GetIDsOfNames [6]Invoke
// 从第 7 号槽（偏移 56）起才是下面的方法。

// 三维向量。X/Y/Z/Length 都可读可写。
struct IVector3D : public IDispatch
{
    virtual HRESULT __stdcall get_X(double* p) = 0;      // [7]
    virtual HRESULT __stdcall put_X(double v) = 0;       // [8]
    virtual HRESULT __stdcall get_Y(double* p) = 0;      // [9]
    virtual HRESULT __stdcall put_Y(double v) = 0;       // [10]
    virtual HRESULT __stdcall get_Z(double* p) = 0;      // [11]
    virtual HRESULT __stdcall put_Z(double v) = 0;       // [12]
    virtual HRESULT __stdcall get_Length(double* p) = 0; // [13]
    virtual HRESULT __stdcall put_Length(double v) = 0;  // [14]
};

// 轴角表示。X/Y/Z 是旋转轴单位向量，Angle 是绕该轴的角度。
// 注意：不是欧拉角三元组。
struct IAngleAxis : public IDispatch
{
    virtual HRESULT __stdcall get_X(double* p) = 0;     // [7]
    virtual HRESULT __stdcall put_X(double v) = 0;      // [8]
    virtual HRESULT __stdcall get_Y(double* p) = 0;     // [9]
    virtual HRESULT __stdcall put_Y(double v) = 0;      // [10]
    virtual HRESULT __stdcall get_Z(double* p) = 0;     // [11]
    virtual HRESULT __stdcall put_Z(double v) = 0;      // [12]
    virtual HRESULT __stdcall get_Angle(double* p) = 0; // [13]
    virtual HRESULT __stdcall put_Angle(double v) = 0;  // [14]
};

// 六轴传感器。应用每帧来取一次。
struct ISensor : public IDispatch
{
    virtual HRESULT __stdcall get_Translation(IVector3D** p) = 0;  // [7]
    virtual HRESULT __stdcall get_Rotation(IAngleAxis** p) = 0;    // [8]
    virtual HRESULT __stdcall get_Device(IDispatch** p) = 0;       // [9]
    virtual HRESULT __stdcall get_Period(double* p) = 0;           // [10]
};

// 按键。索引从 0 开始。
struct IKeyboard : public IDispatch
{
    virtual HRESULT __stdcall get_Keys(long* p) = 0;                    // [7]
    virtual HRESULT __stdcall get_ProgrammableKeys(long* p) = 0;        // [8]
    virtual HRESULT __stdcall GetKeyLabel(long index, BSTR* p) = 0;     // [9]
    virtual HRESULT __stdcall GetKeyName(long index, BSTR* p) = 0;      // [10]
    virtual HRESULT __stdcall get_Device(IDispatch** p) = 0;            // [11]
    virtual HRESULT __stdcall IsKeyDown(long index, VARIANT_BOOL* p) = 0; // [12]
    virtual HRESULT __stdcall IsKeyUp(long index, VARIANT_BOOL* p) = 0;   // [13]
};

// 设备对象，最顶层。
struct ISimpleDevice : public IDispatch
{
    virtual HRESULT __stdcall Connect() = 0;                                  // [7]
    virtual HRESULT __stdcall Disconnect() = 0;                               // [8]
    virtual HRESULT __stdcall get_Sensor(ISensor** p) = 0;                    // [9]
    virtual HRESULT __stdcall get_Keyboard(IKeyboard** p) = 0;                // [10]
    virtual HRESULT __stdcall get_Type(long* p) = 0;                          // [11]
    virtual HRESULT __stdcall get_IsConnected(VARIANT_BOOL* p) = 0;           // [12]
    virtual HRESULT __stdcall LoadPreferences(BSTR path) = 0;                 // [13]
    virtual HRESULT __stdcall WriteActions(IDispatch* actions) = 0;           // [14]
    virtual HRESULT __stdcall WriteImages(IDispatch* images) = 0;             // [15]
};

// 版本信息。
struct ITDxInfo : public IDispatch
{
    virtual HRESULT __stdcall RevisionNumber(BSTR* p) = 0;  // [7]
};

// 动作树节点 / 动作图标：我们暂时只提供空壳，
// 有应用会 QI 它们，返回一个能用的空对象比 E_NOINTERFACE 安全。
struct IActionNode : public IDispatch
{
    virtual HRESULT __stdcall get_Children(IDispatch** p) = 0;
};

struct IActionImage : public IDispatch
{
    virtual HRESULT __stdcall get_Source(BSTR* p) = 0;
};

}  // namespace orbi::tdx
