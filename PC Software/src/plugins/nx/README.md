# OrbiNX

Orbi Studio 的 Siemens NX 2312 原生导航插件。`OrbiNX.dll` 在 `ugraf.exe` 内运行，读取 `Local\OrbiRuntime`，通过 `UF_VIEW` API 驱动当前工作视图。

## 安装

在 Orbi Studio 的集成页选择 Siemens NX，点击「安装 / 修复」。安装器会：

- 把 `OrbiNX.dll` 放在 `plugins\nx\ugii_dir\v2312\startup\OrbiNX.dll`；
- 在 `HKCU\Environment` 写入三个 User 变量（覆盖 Machine 级 3DxWare 值）：
  `UGII_3DCONNEXION_DIR`、`UGII_3DCONNEXION_DIR32`、`UGII_3DCONNEXION_LIBRARY`；
- 在 `<NX>\UGII\ugii_env.dat` 追加 Orbi 配置块，并保留原文件备份；
- 把改动前的 User 环境原值记入 `%APPDATA%\Orbi\integration-nx.json`。

安装或修改后必须完全退出所有 `ugraf.exe`，再从桌面/开始菜单重新启动 NX（旧 cmd/PowerShell 里启动会继承旧环境）。「移除集成」会同时恢复 `ugii_env.dat` 和 User 环境变量。

## 构建

```bat
cl /nologo /O2 /LD OrbiNX.c user32.lib /Fe:OrbiNX.dll
```

CMake 目标为 `OrbiNX`。导出 `ufsta` 与 `ufusr_ask_unload`；不链接 NX import lib，运行时从 `libufun.dll` / `libugopenint.dll` 解析所需 `UF_*` 函数。`ufsta` 在 NX UI 线程创建隐藏窗口和定时器，所有视图调用都在该定时器内执行。

## 轴映射与调参

共享内存轴顺序为 `X Y Z Rx Ry Rz`：

| 轴 | 动作 | 默认符号 |
|---|---|---:|
| X / Y | 水平 / 垂直平移 | `+1` / `+1` |
| Z | 缩放 | `-1` |
| Rx / Ry / Rz | 绕视图右 / 上 / 法向旋转 | `-1` / `-1` / `-1` |

`%APPDATA%\Orbi\nx-tuning.ini` 每 0.4 秒重读，可调 `gain`、`rot`、`pan`、`zoom`、`deadzone`、`pan_base`、`signTX`~`signRZ`、`verbose`、`poll_ms`、`state`；缺省即使用上表符号（`gain=1.0, rot=2.16, pan=1.04, zoom=1.4`）。旋转轴会按当前视图矩阵转换为绝对方向，随当前视角变化。

仅当 `magic/version` 正确、`FlagConnected` 置位、`seq` 在 0.3 秒内更新且 NX 在前台时才输出运动；`FlagOutputOn` 不是必要条件。只调用视图 API，不修改零件数据；按钮暂未映射。

## 诊断

日志在 `%APPDATA%\Orbi\orbi-nx.log`，`verbose=1` 输出每帧轴值、视图矩阵、中心、缩放和 API 返回码。若 NX 没反应，先确认 `ugraf.exe` 模块列表中是 `OrbiNX.dll` 而非 `3DxNX.dll`，并检查 HKCU 下三个 `UGII_3DCONNEXION_*` 与 `ugii_env.dat`。
