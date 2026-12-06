# SolidWorks Add-in 集成踩坑记录

2026-12-06 在 SOLIDWORKS 2026 SP0.0 实机验证。OrbiStudio 通过共享内存向插件提供六轴数据，插件已能驱动前台零件视图。持续拨动时，日志记录到约 60–64 Hz 的视图命令更新率，最长帧间隔约 33 ms。这里的更新率来自插件日志，屏幕渲染帧率需单独测量。

## 故障与修复

### HID 数据到达插件，视图没有响应

旧日志中的 `tick#` 行显示 `seq` 持续变化、`flags=0x1` 且轴值随拨动变化。真正的断点在 `updateViewFromDevice()`，当时该函数只写 `upd: disabled` 日志。修复后，插件从 `Local\OrbiRuntime` 读取六轴数据，获取 `ISldWorks::ActiveDoc` 和 `IModelDoc2::ActiveView`，然后调用 `IModelView`。相关代码位于 [OrbiSwAtl.cpp](../src/plugins/solidworks/Atl/OrbiSwAtl.cpp)。

### COM 对象在类厂里被提前释放

`CComObject::CreateInstance` 返回引用计数为 0 的对象。原类厂在 `QueryInterface` 后直接调用 `Release`，成功时会把刚交给调用方的引用减到 0。类厂现在先用 `AddRef` 持有临时引用，再执行 `QueryInterface`，最后只释放临时引用。`DllCanUnloadNow` 同时检查服务器锁和 ATL 模块锁。修复后，插件的运行时状态由 `COrbiSwAddin` 实例持有。[ModuleAtl.cpp](../src/plugins/solidworks/Atl/ModuleAtl.cpp)

`ISwAddin` 的 IID 为 `{DA306A0D-EAC5-4406-8610-B1DA805D9270}`。本机 `swpublished.tlb` 的 vtable 定义显示它继承 `IUnknown`，槽 3 是 `HRESULT ConnectToSW(IDispatch*, long, VARIANT_BOOL*)`，槽 4 是 `HRESULT DisconnectFromSW(VARIANT_BOOL*)`。成功连接时通过第三个参数返回 `VARIANT_TRUE`。

### 空闲回调能驱动视图，但更新间隔不稳定

中间版本通过 `IConnectionPoint::Advise` 订阅 `DSldWorksEvents::OnIdleNotify`（DISPID 20）。实机确认能动后，日志仍出现约 4.3 秒和 6.6 秒的帧间隔，对应采样窗口内的单帧视图调用链最长约 60 ms。该实验说明即使设置定时器唤醒消息循环，空闲回调的到达间隔也无法满足本机的持续输入。

最终版在 `ConnectToSW` 所在的 SOLIDWORKS UI 线程创建 `HWND_MESSAGE` 窗口，以 10 ms 的请求间隔启动 `WM_TIMER`。窗口过程先确认 SOLIDWORKS 位于前台且根所有者窗口可用，再读取数据和更新视图。卸载时停止定时器、销毁消息窗口并释放 COM 引用。历史上的窗口定时器版本曾伴随崩溃，当时的崩溃原因未单独确认。修复引用计数并改用独立消息窗口后，本轮实机持续操作及退出均通过。

OrbiStudio 和插件各自采样。插件根据 `seq` 更新输入时间，在两次发布之间可继续使用最近的样本，超过 50 ms 没有新样本或连接标志清除时停止应用。视图增量根据单调时钟测得的时间差计算，并把单步时间限制在 33 ms，避免窗口切换后补算整段移动。

## 视图 API

下表中的 DISPID 来自本机 SOLIDWORKS 2026 的 `sldworks.tlb`。插件通过 `IDispatch::Invoke` 调用，双参数方法按 COM Automation 规则倒序传入参数。

| 接口成员 | DISPID | 用途 |
|---|---|---|
| `ISldWorks::ActiveDoc` | `0x01` | 获取活动文档 |
| `IModelDoc2::ActiveView` | `0x10002` | 获取活动视图 |
| `IModelView::RotateAboutCenter` | `0x1A` | 用 `Rx`、`Ry` 绕屏幕 X、Y 轴旋转 |
| `IModelView::RollBy` | `0x46` | 用 `Rz` 绕视线轴滚转 |
| `IModelView::TranslateBy` | `0x19` | 用 `X`、`Y` 平移，API 参数以米计 |
| `IModelView::ZoomByFactor` | `0x18` | 用 `Z` 计算缩放倍率 |

本机类型库包含上表的旋转方法。早期实验使用的 `Rotation3D` 未出现在 `IModelView` 中。`IActiveDoc2` 和 `IActiveView` 面向原生接口指针，当前 Automation 路径使用可返回 `IDispatch*` 的 `ActiveDoc` 和 `ActiveView`。

## 复测与日志

1. 退出 SOLIDWORKS 后替换已注册的 `build\Orbi-SolidWorks.dll`。运行中的 SOLIDWORKS 会锁住该文件。本次常规 Ninja 构建挂起，部署的 DLL 由 MSVC 直接编译链接。
2. 从桌面启动 SOLIDWORKS，确认工具 → 插件中启用了 **Orbi 3D Mouse**。启动 OrbiStudio 并打开一个零件，使零件窗口处于前台。本次实测共享状态为 `flags=0x1`，仅设置设备连接位即可驱动插件。
3. 连续拨住 Orbi 约 5 秒，再分别试旋转、滚转、平移和缩放。在 `%TEMP%\OrbiSwAtl.log` 中检查以下阶段。

~~~text
[atl] ConnectToSW cookie=25, UI timer started
[atl] shared memory connected
[atl] applied first motion frame seq=22744
[atl] motion 63.7 Hz, max frame gap 31.7 ms, max API time 7.7 ms
[atl] DisconnectFromSW
~~~

没有 `ConnectToSW` 时，先核对插件勾选状态和 `InprocServer32` 指向的 DLL。连接后没有 `shared memory connected` 时，用 `shmread.exe` 检查共享内存。已经读到轴值而视图未响应时，检查活动文档、前台状态，以及日志中的 API 名称和 `HRESULT`。卡顿时对照 `max frame gap` 与 `max API time`，分别检查调度间隔和单帧调用链耗时。

工具启动时曾出现 `0x80000003`，未找到对应的新崩溃转储或故障模块。本次桌面启动、加载插件、视图操作和退出均留下实机记录。

## 调试工具

| 工具 | 路径 | 用途 |
|---|---|---|
| `comprobe.exe` | `software/build/` | dump COM 对象 vtable |
| `tlbdump.exe` | `software/build/` | 列 TLB 的接口 / IID / DISPID |
| `libid.exe` | `software/build/` | 打印 TLB 的 LIBID |
| `shmread.exe` | `software/build/` | 直接读 `Local\OrbiRuntime`，验证共享内存 |
| `hidprobe.exe` | `software/build/` | HID 设备枚举 |
| `orbi-monitor.exe` | `software/build/` | 实时读设备轴值 |
| `viewtest.exe` | `%TEMP%\orbi-audit\` | 实机验证 SolidWorks 视图 API（audit 产出） |
| `tlbdeep.exe` | `%TEMP%\orbi-audit\` | 任意 TLB 的详细 dump |
| 完整反汇编 | `%TEMP%\orbi-audit\tdxsw-disasm.txt` | 28 MB，TDxSW64 全量 |
| 审计报告 | `%TEMP%\orbi-audit\AUDIT-REPORT.md` | audit 的完整结论 |
| 崩溃转储 | `%LOCALAPPDATA%\SolidWorks\CXPD\<时间戳>\*.dmp` | SolidWorks 崩溃现场 |
| 插件日志 | `%TEMP%\OrbiSwAtl.log` | 插件启动、共享内存、视图更新统计和 API 错误 |

---

## 本机注册表记录

```
HKLM\SOFTWARE\SolidWorks\Addins\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}
    (default)              = 1
    Title                  = Orbi 3D Mouse
    Description            = Orbi 空间鼠标适配
    DesktopAddinType       = 2
    3DExperienceAddinType  = 2

HKLM\SOFTWARE\SolidWorks\SolidWorks 2026\Addins\{7E4F2A91-...}
    (default)   = 0
    Title       = Orbi 3D Mouse
    Description = Orbi SpaceMouse
    Default     = 1

HKCU\Software\SolidWorks\AddInsStartup\{7E4F2A91-...} = 1

HKLM\SOFTWARE\Classes\CLSID\{7E4F2A91-...}
    (default)                = Orbi 3D Mouse
    InprocServer32 (default) = ...\build\Orbi-SolidWorks.dll
    InprocServer32 ThreadingModel = Apartment
    ProgID                   = Orbi.SwAddin.1
    VersionIndependentProgID = Orbi.SwAddin
    Programmable             = （空）
```

本机曾手动添加 SOLIDWORKS 2026 版本专用键。当前 DLL 的注册入口写入通用插件项、COM 注册和用户启动项。早期试验观察到 SOLIDWORKS 会重写用户配置中的 AddInsEntitlement 值。


---

<details>
<summary>早期加载、注册和 3Dconnexion 对照记录</summary>

以下保留早期失败版本的日志与分析。当时的接口猜测和崩溃归因以本文前面的类型库核对和实机结果为准。

## 1. 参照对象

3Dconnexion 的官方插件 `D:\3DConnexion\3DxWare\3DxSolidWorks\TDxSW64.dll`（2.7 MB，原生 ATL）。

它的 vtable（用 `comprobe.exe` 探得）：

```
[0] QueryInterface        RVA 0x2D6A
[1] AddRef                RVA 0x5EA7
[2] Release               RVA 0x2C02
[3] GetTypeInfoCount      RVA 0x69B0
[4] GetTypeInfo           RVA 0x60BE
[5] GetIDsOfNames         RVA 0x422D
[6] Invoke                RVA 0x4D86
[7] ConnectToSW           RVA 0x4D45
[8] DisconnectFromSW      RVA 0x7DC4
```

接口探测（`comprobe.exe` QI）：

```
ISwAddin                        ✓
ISwPEManager                    ✓
ITDxSW                          ✓（它自己的私有接口）
ISwAddinBroker                  ✗
ISwPointInferenceBroker         ✗
ISwAddinLicenseManager          ✗
ISwAddinAdvancedOptionBroker    ✗
IDocView / ISwViewMouse         ✗
```

**结论：那 4 个 broker 不是必需的**，参考实现也只实现 ISwAddin + ISwPEManager。

---

## 2. SolidWorks 的实际行为（日志实测）

我们的插件埋了完整日志（`%TEMP%\OrbiSwAtl.log`）。

**每次启动都是同一个模式：**

```
[atl] ctor
[atl] QI {00000000-0000-0000-C000-000000000046}   IUnknown    → OK
[atl] QI {00000000-0000-0000-C000-000000000046}   IUnknown    → OK
[atl] QI {DA306A0D-EAC5-4406-8610-B1DA805D9270}   ISwAddin    → OK
[atl] QI {043ABA21-BC20-4C46-A8D4-C8C0B67707A9}   ISwPointInferenceBroker      → E_NOINTERFACE
[atl] QI {F8D48077-9710-4661-81AF-5AFB30000E99}   ISwAddinBroker               → E_NOINTERFACE
[atl] QI {1C0CCD98-368B-4CD3-B168-901395224693}   ISwAddinLicenseManager       → E_NOINTERFACE
[atl] QI {E6B7D1B1-8A1A-468F-AF16-98CEFEA09266}   ISwAddinAdvancedOptionBroker → E_NOINTERFACE
[atl] QI {BD338499-242A-4413-9193-5EB618C2DFAD}   ISwPEManager                 → OK
[atl] GetTypeInfoCount
[atl] dtor
```

**`ConnectToSW` 一次都没被调用。** 两种调用方式（vtable[7] / `IDispatch::Invoke`）都埋了日志，一条都没触发。

---

## 3. 已验证可行的部分

| 项 | 状态 | 证据 |
|---|---|---|
| DLL 编译 | ✓ | `Orbi-SolidWorks.dll` 27 KB |
| COM 注册 | ✓ | `CoCreateInstance` 成功创建对象 |
| 类厂 | ✓ | `IClassFactory` 正常 |
| vtable 布局 | ✓ | `[7]` = `ConnectToSW`，实测能调通（返回 `E_INVALIDARG`，因为传了 null pSw） |
| 接口集合 | ✓ | 跟 3Dconnexion 完全一致 |
| 注册表 | ✓ | 全套对齐（含 ProgID / TypeLib / DesktopAddinType） |
| SolidWorks 识别 | ✓ | 插件列表里显示 "Orbi 3D Mouse"，勾选能保持 |
| 进到我们的代码 | ✓ | `ctor` / `dtor` 都执行 |
| **ConnectToSW** | ✗ | **从不被调用** |

---

## 4. 踩过的坑（按严重程度）

### 坑 1：`_pAtlModule` 空指针 → 崩溃

**症状**：`orbi-solidworks:0x1791`，访问违例，访问地址 `0x0`。

**反汇编定位**：

```asm
mov  rcx, qword ptr [180007470h]   ; _pAtlModule → NULL
mov  rax, qword ptr [rcx]          ; 解引用 NULL
call qword ptr [rax+8]
```

**原因**：只用了 `CComObject`，没有 ATL 的全局模块对象，`_pAtlModule` 是空。

**修复**：

```cpp
class COrbiAtlModule : public CAtlModuleT<COrbiAtlModule> {};
COrbiAtlModule _AtlModule;
```

### 坑 2：`CAtlDllModuleT` 污染进程 → 崩 Design Checker

**症状**：`Dsgnchku.dll:0x2185A`（SolidWorks 自己的模块）。

**原因**：`CAtlDllModuleT::DllMain` 会动进程级状态（窗口类/钩子/注册表），影响同进程的其他 add-in。

**修复**：改用最小 `CAtlModuleT`，**不调用** `_AtlModule.DllMain`。

### 坑 3：`GetTypeInfoCount` 返回 1 → 必崩 Design Checker

**症状**：`Dsgnchku.dll:0x2185A`，访问地址 `0x7FFF00000001`。

**已验证跟类型库来源无关**：

| 类型信息方案 | 结果 |
|---|---|
| 手写版，`LoadRegTypeLib(LIBID_SldWorks, 0, 0)` | 崩（`TYPE_E_LIBNOTREGISTERED`） |
| 手写版，`LoadTypeLibEx("swpublished.tlb")` | 崩 |
| ATL `IDispatchImpl`（自动加载类型库） | 崩 |
| `CreateDispTypeInfo`（内存构造） | 崩 |
| 自建 `OrbiSw.tlb` + `LoadTypeLibEx` | 崩 |
| **`GetTypeInfoCount` 返回 0** | **不崩** |

**结论：SolidWorks 2026 在拿到"有类型信息"这个回答后，走的某条路径会把 Design Checker 带崩。**

### 坑 4：`ISwAddin` 接口缺 `__declspec(uuid)`

ATL 的 `COM_INTERFACE_ENTRY(ISwAddin)` 宏靠 `__uuidof` 找 IID，必须在接口上声明：

```cpp
struct __declspec(uuid("DA306A0D-EAC5-4406-8610-B1DA805D9270")) ISwAddin : public IDispatch
```

或者用 `COM_INTERFACE_ENTRY_IID(IID_ISwAddin, ISwAddin)`。

### 坑 5：`CAtlDllModuleT` 要求 `_USRDLL`

```
error C2338: static assertion failed: 'CAtlDllModuleT<T>' must be used with either _WINDLL or _USRDLL defined
```

CMake 里加 `target_compile_definitions(... PRIVATE _USRDLL)`。

### 坑 6：SolidWorks 加载中时无法编译

`LNK1104: 无法打开文件 "Orbi-SolidWorks.dll"` —— 文件被 SolidWorks 进程锁定。

**编译前必须先关掉 SolidWorks。**

### 坑 7：`QueryInterface` 不能重复声明

`CComObjectRootEx` 已经通过 `COM_MAP` 提供了 `QueryInterface`，想在类里覆盖会编译报错：

```
error C2535: 已经定义或声明成员函数
```

要加 QI 日志，只能靠 `_ATL_DEBUG_QI` 宏 + `OutputDebugString` 捕获。

---

## 5. 注册表参考

### 3Dconnexion（能工作）

```
HKLM\SOFTWARE\SolidWorks\Addins\{7B9E5423-5CD9-401A-94A8-D87AF12415CE}
    (default)              = 1
    Title                  = 3Dconnexion Add-In for SOLIDWORKS
    Description            = 3Dconnexion Add-In for SOLIDWORKS (v. 3.9.0.22141)
    DesktopAddinType       = 2
    3DExperienceAddinType  = 2

HKCU\Software\SolidWorks\AddInsStartup\{7B9E5423-...} = 1
HKCU\Software\SolidWorks\AddInsEntitlement\{7B9E5423-...}
    DesktopAddinType = 2

HKLM\SOFTWARE\Classes\CLSID\{7B9E5423-...}
    (default)                = TDxSW Class
    InprocServer32  (default)= D:\3DConnexion\3DxWare\3DxSolidWorks\TDxSW64.dll
    InprocServer32  ThreadingModel = Apartment
    ProgID                   = TDxSW.TDxSW.1
    VersionIndependentProgID = TDxSW.TDxSW
    Programmable             = （空）
    TypeLib                  = {E1CFFED9-B7CA-440E-A89E-053765366479}

HKLM\SOFTWARE\Classes\TypeLib\{E1CFFED9-B7CA-440E-A89E-053765366479}\1.0\0\win64
    (default) = D:\3DConnexion\3DxWare\3DxSolidWorks\TDxSW64.dll   ← 指向 DLL（内嵌类型库）
```

### Orbi 当时的注册表

```
HKLM\SOFTWARE\SolidWorks\Addins\{7E4F2A91-3B5C-4D8E-9A1F-6C2D8B0E5F37}
    (default)              = 1
    Title                  = Orbi 3D Mouse
    Description            = Orbi 空间鼠标适配
    DesktopAddinType       = 2
    3DExperienceAddinType  = 2

HKCU\Software\SolidWorks\AddInsStartup\{7E4F2A91-...} = 1
HKCU\Software\SolidWorks\AddInsEntitlement\{7E4F2A91-...}
    DesktopAddinType = 2   （手动改过，原为 0）

HKLM\SOFTWARE\Classes\CLSID\{7E4F2A91-...}
    (default)                = Orbi 3D Mouse
    InprocServer32  (default)= ...\build\Orbi-SolidWorks.dll
    InprocServer32  ThreadingModel = Apartment
    ProgID                   = Orbi.SwAddin.1
    VersionIndependentProgID = Orbi.SwAddin
    Programmable             = （空）
    TypeLib                  = {C71C31CD-898C-11D4-AEF6-00C04F603FAF}  ← 暂时指向 swpublished
```

### 其它 add-in 对照

**嘉立创Ican 工具箱**（能工作，是 .NET 组件）：

```
HKLM\SOFTWARE\SolidWorks\Addins\{09a1056b-...}
    (default)              = 0        ← 注意是 0，说明这个值不是加载开关
    Title                  = 嘉立创Ican工具箱
    Description            = ...

HKLM\SOFTWARE\Classes\CLSID\{09a1056b-...}
    (default)                = Ican工具箱.SwAddin
    InprocServer32           = mscoree.dll       ← .NET 垫片
    ProgId                   = Ican工具箱.SwAddin
    Implemented Categories\{62C8FE65-4EBB-45e7-B440-6E39B2CDBF29}   ← CATID_ManagedComponent
```

---

## 6. 关键接口信息

**ISwAddin**（在 `swpublished.tlb` 里，`sldworks.tlb` 里没有）：

```
IID       {DA306A0D-EAC5-4406-8610-B1DA805D9270}
类型      dispinterface（TKIND_DISPATCH）
方法      [1] ConnectToSW(IDispatch* pSw, long cookie)
          [2] DisconnectFromSW()
```

**SWPublished 类型库**：

```
LIBID     {C71C31CD-898C-11D4-AEF6-00C04F603FAF}
版本      34.0
库名      SWPublished
文件      D:\SolidWorks 2026\SOLIDWORKS\swpublished.tlb（44 KB）
注意      **没有注册到 HKCR\TypeLib**，LoadRegTypeLib 会返回 TYPE_E_LIBNOTREGISTERED
          手动注册后（v34.0，win64）LoadRegTypeLib 才能成功
```

**SldWorks 类型库**：

```
LIBID     {83A33D31-27C5-11CE-BFD4-00400513BB57}
版本      22.0（2026），另有 1.0（老版）
```

---

## 7. 当时的代码结构

```
software/src/plugins/solidworks/
├── OrbiSwAddin.h/cpp        ← 手写 COM 版（保留，不工作但能编译）
├── Module.cpp
├── OrbiSwAddin.def
└── Atl/                     ← ATL 版（当前使用）
    ├── OrbiSwAtl.h/cpp      ← CComObjectRootEx + CComCoClass + 手写 IDispatch
    ├── ModuleAtl.cpp        ← DllMain / 类厂 / 注册
    ├── OrbiSwAtl.def
    ├── OrbiSw.idl           ← 类型库定义（ISwAddin + coclass）
    └── （build/OrbiSw.tlb）  ← midl 生成
```

**CMake 关键配置**：

```cmake
target_include_directories(OrbiSolidWorks PRIVATE "${ATL_INCLUDE}")
target_compile_definitions(OrbiSolidWorks PRIVATE _USRDLL)
target_link_libraries(OrbiSolidWorks PRIVATE OrbiCore ole32 oleaut32 uuid user32 advapi32)
```

---

## 8. 待验证的假设

| 假设 | 怎么验 |
|---|---|
| SolidWorks 2026 有 add-in 白名单/签名校验 | ProcMon 抓启动时的文件/注册表访问 |
| `ConnectToSW` 在特定条件下才调用（比如打开文档后） | 已试：打开文档也不调 |
| 我们的对象缺某个隐蔽接口（`IProvideClassInfo2` 等） | 反汇编 TDxSW64 对比 |
| SolidWorks 需要 `CLSID\Implemented Categories` | 嘉立创有，3Dconnexion 没有 → 排除 |
| 类型库必须自己生成且注册方式一致 | 已试自建 TLB，仍崩 |
| **SolidWorks 2026 对第三方 add-in 加了硬限制** | 待确认——如果这样，只能走键鼠方案 |

---

## 9. 备选方案（如果插件路线走不通）

**共享内存 + 键鼠注入**：

```
OrbiStudio.exe ──共享内存──> （OrbiSharedState，已实现）
             └──键鼠输出──> SendInput（已实现）

SolidWorks 里的操作：
  · 视图旋转 → 模拟中键拖动（精度差）
  · 缩放     → 滚轮
  · 平移     → 中键 + 方向
```

精度不如原生插件，但**能用**。`OrbiSharedState` 共享内存已经在跑，插件随时能接回来。

---

## 10. 调试工具

| 工具 | 路径 | 用途 |
|---|---|---|
| `comprobe.exe` | `build/` | dump COM 对象 vtable、测试 CoCreateInstance |
| `tlbdump.exe` | `build/` | 列 TLB 的接口 / IID / DISPID |
| `libid.exe` | `build/` | 打印 TLB 的 LIBID / 版本 / 库名 |
| `hidprobe.exe` | `build/` | HID 设备枚举与描述符解析 |
| `orbi-monitor.exe` | `build/` | 实时读设备轴值 |
| 崩溃转储 | `%LOCALAPPDATA%\SolidWorks\CXPD\<时间戳>\*.dmp` | SolidWorks 崩溃现场 |
| 插件日志 | `%TEMP%\OrbiSwAtl.log` | ATL 版每次调用记录 |

**minidump 解析**：见本文档配套脚本（PowerShell 直接读 `MINIDUMP_HEADER` → `ExceptionStream` → `ModuleListStream`，能拿到异常代码、崩溃模块、偏移）。

</details>
