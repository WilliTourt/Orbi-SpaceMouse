# TDxInput 兼容层（路线 2 的钥匙）

> 状态：**接口层已验证通过，第三方软件实机未测**
> 最后验证：2026-12-06
> 代码：`src/compat/tdxinput/`，产物 `build/OrbiTdxInput.dll`

---

## 1. 它解决什么问题

有些软件（SketchUp、Cinema 4D、Maya、Unity、Unreal，以及装了 3Dconnexion 插件的 SolidWorks / Inventor / Creo / AutoCAD / Revit）只认 3Dconnexion 那一套 COM 接口。它们开机时去找系统里那个叫 `TDxInput` 的入口，找不到就当没有 3D 鼠标。

这个 DLL 的作用只有一件：**在那个入口上应答，然后把请求转成 Orbi 的数据**。

```
应用 ──CoCreateInstance(TDxInput.Sensor)──> 系统入口
                                              │
                              ┌───────────────┴────────────────┐
                              │ 没装兼容层：加载 3Dconnexion 的  │
                              │ 装了兼容层：加载 OrbiTdxInput.dll│
                              └───────────────┬────────────────┘
                                              ▼
                                   读 Local\OrbiRuntime
                                              ▲
                                      OrbiStudio.exe
```

它本身不读设备、不算曲线、不发命令——**它不是第二个程序，只是一个转接头**。

---

## 2. 为什么能顶替

COM 的规矩是「接口契约高于一切」。应用只知道两件事：

- CoClass 的 **CLSID**（例如 Sensor 是 `{85004B00-1AA7-4777-B1CE-8427301B942D}`）
- 接口的 **IID** 和方法在 vtable 里的**顺序**

它不查 DLL 路径、不查数字签名、不查设备是不是原厂的。

我们只写 `HKCU\Software\Classes\CLSID\{...}\InprocServer32`，而 **HKCU 优先于 HKLM**，所以系统会先加载我们的 DLL。原来的 3Dconnexion 注册纹丝不动，卸掉这几个键就恢复原样。

8 个 CoClass / 接口的 GUID 与 vtable 布局全部来自对 `TDx.TDxInput.dll` 的反射实测，见 `3DxWare逆向/docs/04-COM寄生虫路线.md`。**方法顺序一个都不能挪**，挪一个槽应用就会调到野指针上。

---

## 3. 实测结果（2026-12-06）

| 验证项 | 方法 | 结果 |
|---|---|---|
| 8 个 CoClass 能创建 | `OrbiTdxProbe direct` | 6/6 全通过（ActionNode/ActionImage 未列入探针） |
| 接口方法可调 | 取 Translation / Rotation / Period / Keyboard | 全部返回合理值 |
| 数据是活的 | 开 OrbiStudio 后连续采样 | `IsConnected=TRUE`、`Period=0.016 s (62.5 Hz)` 来自共享内存真实值 |
| 系统入口被顶替 | `regsvr32` 后 `OrbiTdxProbe registered` | `CoCreateInstance` 返回 S_OK |
| 可干净卸载 | `regsvr32 /u` | HKCU 键清空，系统恢复原状 |

**没验证的**：任何一个真实的第三方软件是否认这套实现。这是下一步唯一要回答的问题。

---

## 4. 怎么用

```powershell
cd 'E:\Folders\Documents\Dev\Full Projects\Orbi\software'

.\build.cmd                    # 编译
.\register-tdx.cmd             # 接管入口（只写 HKCU）
.\unregister-tdx.cmd           # 撤销

# 验收
.\build\OrbiTdxProbe.exe direct watch    # 不碰注册表，看数据流
.\build\OrbiTdxProbe.exe registered      # 看系统入口指向谁
```

启动 OrbiStudio 后再跑 `watch`，转动设备应该看到数值跟着变。

**已经在运行的程序不会自动换人**，改完注册要重启那个程序。

---

## 5. 已知限制（按重要性）

1. **`IDispatch::Invoke` 没实现**（返回 `E_NOTIMPL`）。
   C++ 应用直接调 vtable，不受影响。走 late binding 的脚本/托管应用会拿不到方法。
   要不要补取决于实测遇到谁。

2. **事件（`IConnectionPointContainer`）没实现**。
   订阅 `SensorInput` 的应用会 QI 失败然后退回轮询。轮询型完全没问题，事件型会拿不到驱动，需要看具体应用。

3. **按键只暴露 2 个物理键**。
   固件其实有单击/双击/长按 6 个状态位，但那套属于 OrbiStudio 自己的映射引擎。给外部应用时按物理键更符合直觉。

4. **`GetTypeInfoCount` 返回 0**（没有类型信息）。
   SolidWorks 那边踩过的坑：返回 1 会让宿主去取类型库，反而出错。

5. **只做了 x64**。
   32 位应用（少数老 CAD 插件）会走到 `WOW6432Node` 里原来那套。要支持得编一份 x86 再注册到 `HKCU\Software\Classes\WOW6432Node\CLSID`。

---

## 6. 跟 3DxWare 共存的问题

这台机器上 3DxWare 还在，有几样东西是活的：

| 组件 | 状态 | 影响 |
|---|---|---|
| `Mgl3DCtlrRPCService`（3Dconnexion Broker Service） | 运行中，LocalSystem，自动启动 | 可能持有设备/对外提供接口，正式用之前应停掉 |
| `3dxkmj.sys` / `3dxshim.sys` | 已加载 | 会在系统里造一个虚拟手柄（`3Dconnexion KMJ Emulator`） |
| `3DxService.exe` / `3DxSmartUi.exe` | 没在跑 | 一旦启动就会和兼容层抢同一个入口 |

**两边同时活着没有收益，只有冲突。** 原则：

- 用兼容层时，别让 3DxWare 的服务和 UI 起来。
- 兼容层注册是 HKCU 覆盖，3DxWare 自己的 UI 起来时也可能连到我们身上（它会 `CoCreateInstance(TDxInput)` 找设备）。
- 最终形态是用户卸掉 3DxWare，那时这些冲突自然消失。

---

## 7. 下一步

1. **拿一个真实软件验证**（最高优先级）。首选 SolidWorks：它装了官方插件 `D:\3DConnexion\3DxWare\3DxSolidWorks\TDxSW64.dll`，插件会自己去 `CoCreateInstance(TDxInput)`。
   判据：注册兼容层 → 启动 OrbiStudio → 启动 SOLIDWORKS → 打开零件 → 推设备 → 模型动。
   动 = 路线成立；不动 = 看插件是不是还依赖 3DxWare 的公共库。
2. 如果插件依赖太重，退到 navlib 或自研出口。
3. 补 `IDispatch::Invoke`（等实测确认有应用需要）。
4. 需要 32 位支持时补 x86 份。
