# Orbi Changelog

## Firmware

### v1.1.7 — 2026-12-24

- 修复正式版（`ORBI_DEBUGGING = 0`）下 BLE 连接参数更新失效的问题，链路提速重新生效。
  Fixed the BLE connection parameter update being compiled out in release builds (`ORBI_DEBUGGING = 0`); the link speed-up works again.
- 修复上位机触发 USB 下载模式时无响应、不重启，以及 BLE 命令收不到应答的问题；新增 `UsbDownload` 黄色灯效。
  Fixed USB going silent and not rebooting when download mode was requested from the app, and missing acknowledgements for BLE commands; added the yellow `UsbDownload` LED effect.

### v1.1.6 — 2026-12-18

- USB 状态快照更新：STATUS 加入电量百分比、硬件版本字符串、USB 已挂载标志；固件说明与联调配套 Orbi Studio v1.4.1。
  USB status report update: STATUS gains battery percent, hardware revision string and a USB-mounted flag; shipped together with the Orbi Studio v1.4.1 USB integration.
- 清理遗留的 TODO 标记，日志宏统一收进 `ORBI_DEBUGGING`。
  Cleared old TODO markers; log macros unified under `ORBI_DEBUGGING`.

### v1.1.5 — 2026-12-14

- 修复进入 ROM USB 下载模式时 USB-Serial-JTAG 无法枚举的问题：复位前卸载 TinyUSB，并把共享 USB PHY 交还 USB-Serial-JTAG。
  Fixed USB-Serial-JTAG enumeration when entering ROM USB download mode: TinyUSB is uninstalled and the shared USB PHY is handed back to USB-Serial-JTAG before reset.

### v1.1.4 — 2026-12-14

- 修复已插入 USB 时 BLE 重新打开的问题；有线模式下 BLE 断开连接并停止广播，拔线后恢复。
  Fixed BLE reopening while USB was mounted; in wired mode BLE disconnects and parks its advertising, and resumes when the cable is removed.

### v1.1.3 — 2026-12-14

- 双模达成：USB HID 与 BLE HID 两条传输并存，按 VBUS 插拔自动切换；USB 挂载时 BLE 连接被断开并挂起。
  Dual mode achieved: USB HID and BLE HID coexist and switch automatically on VBUS plug and unplug; while USB is mounted the BLE link is disconnected and parked.
- 新增 USB 配置通道：HID Feature Report ID 2（63 字节），读配置、写配置、命令、读状态；USB 下配对类命令返回 `BadState`。
  Added the USB configuration channel: HID Feature Report ID 2 (63 bytes) for reading configuration, writing configuration, commands and status; pairing commands return `BadState` over USB.
- 配置协议重构为 `CfgRW` 核心与 `CfgBle`、`CfgUsb` 两个后端。
  Configuration protocol refactored into a `CfgRW` core with `CfgBle` and `CfgUsb` back ends.

### v1.1.1 — 2026-12-14

- 版本迭代；随后进入 USB HID 实现阶段，整理传输层目录并加入 USB 描述符。
  Version bump; the USB HID implementation followed, with the transport folder reorganised and USB descriptors added.

### v1.1.0 — 2026-12-12

- 固件具备有线 USB 连接能力，USB HID 进入实现阶段。
  Firmware ready for a wired USB connection; USB HID implementation started.

### v1.0.4 — 2026-12-11

- STATUS 增加电池电压与充放电电流信息。
  STATUS gained battery voltage and charge/discharge current.
- 若干版本演进（v1.0.1 – v1.0.3）：配置、标定与蓝牙链路的修复和优化。
  Several iterations (v1.0.1 – v1.0.3): fixes and tuning for configuration, calibration and the Bluetooth link.

### 早期开发要点
  Early dev (2026-11 – 2026-12)

- 磁场解算：L-M 求解器优化，速度约 10 倍；进一步提升精度。
  Magnetic solver: L-M optimised about 10× faster, then precision further improved.
- 标定：加入零位姿态估计，标定流程移到摇杆任务，不阻塞系统启动；改善重新标定。
  Calibration: zero-pose estimation added, calibration moved into the joystick task so it does not block start-up; recalibration improved.
- 配置：BLE 配置读写服务上线，配置字段接入各模块，HID 发送周期随连接间隔动态调整。
  Configuration: BLE configuration read/write service added, config fields wired into every module, HID period adapted dynamically to the connection interval.
- 灯光：WS2812 灯效引擎完成，加入伽马与白平衡控制。
  Lighting: WS2812 effect engine completed, with gamma and white balance control.
- 平台：分区表调整为双 OTA 槽；VID/PID 更新为 `1209:3D01`。
  Platform: partition table adjusted for dual OTA slots; VID/PID updated to `1209:3D01`.
- Orbi Studio 启动，加入 3Dconnexion 兼容层。
  Orbi Studio started, with the 3Dconnexion compatibility layer.

---

## Orbi Studio

### v1.8.0 — 2026-12-29

- 主页软件栏重新设计：软件统一为 40×40 纯图标按钮，在「通用」后固定最多 6 个用户自选软件，其余排在右侧并可按住左键拖动或滚动鼠标滚轮横向查看；悬停气泡显示名称，右键菜单可调整固定项。
  Redesigned the home software bar with uniform 40×40 icon-only buttons: up to six user-pinned apps follow the General button, and the rest sit to the right in a strip that scrolls by dragging or mouse wheel; hover bubbles show names and a right-click menu manages pinned apps.
- 应用集成页面重做：每个软件使用相同的无边框圆角渐变卡片，左侧为图标和名称，右侧为集成状态，下方为不超过 76 个 ASCII 显示宽度的单行提示（中文按 2 计）；绿色表示可用、黄色表示待安装或待开启通道、红色表示不可用或出错。WebSocket 桥接独立为共享通道条，安装/卸载错误统一显示简短中文提示。
  Redesigned Application Integrations around one borderless gradient card layout: icon and name on the left, status on the right and a single-line hint of at most 76 ASCII columns below (CJK counted as two). Green means ready, yellow means setup or channel pending and red means unavailable or failed. The WebSocket bridge moved to its own shared-channel strip, and integration errors now use concise Chinese messages.
- 完善 Siemens NX 2312 适配：同时写入 HKCU 用户环境变量和 `ugii_env.dat`，避免 3DxWare 的环境变量覆盖导致 NX 继续加载原厂插件；改用 NXOpen `View::Concatenate` 在同一帧原子提交旋转、平移和缩放，消除缩放同时旋转时的抖动和残影；旋转轴改为跟随当前视角，并提升默认平移、旋转速度。
  Improved Siemens NX 2312 support: the integration now writes both HKCU user environment variables and `ugii_env.dat`, so NX no longer keeps loading the vendor add-in when 3DxWare variables exist. View changes now use one atomic NXOpen `View::Concatenate` call per frame, eliminating shaking and ghosting during combined zoom and rotation; rotation follows the current view orientation and default pan/rotation speeds were increased.
- 修复应用集成安装/卸载的提权执行：子进程结果改为通过临时结果文件回传；CATIA 安装会自动处理占用 Magellan 通道的 3DxWare 服务并记录启动类型供卸载恢复；NX 集成增加环境备份校验与用户环境原值恢复。
  Fixed elevated integration install/remove on Windows: the child result is now returned through a temporary result file. CATIA setup automatically handles the 3DxWare service occupying the Magellan channel and records its startup type for removal, while NX setup restores both the environment file and the original per-user variables.
- 安装包发布者与版本资源更新为 `WilliTourt` / `1.8.0.0`，主页软件版本显示为 `1.8.0`。
  Installer publisher and version resources are now `WilliTourt` / `1.8.0.0`, and the Software version shown in Studio is `1.8.0`.

### v1.7.3 — 2026-12-29

- 新增 Siemens NX 2312 原生插件 `OrbiNX.dll`：在 NX 进程内读取 Orbi 共享内存，直接驱动当前建模视图；集成页提供 NX 环境配置、安装与移除。
  Added the native `OrbiNX.dll` plugin for Siemens NX 2312: it reads Orbi shared memory inside the NX process and drives the active modeling view directly; the Integrations page configures, installs and removes the NX integration.
- 清理开发期探针与诊断工具，精简插件文档。
  Removed development probe/diagnostic tools and condensed plugin documentation.

### v1.7.2 — 2026-12-29

- 新增 CATIA V5-6R2020 (P3) 支持：Orbi Studio 托管本机 Magellan RPC 桥接进程，自动配置 CATEnv，并在安装和移除时备份、恢复环境文件。
  Added CATIA V5-6R2020 (P3) support: Orbi Studio manages a local Magellan RPC bridge and automatically backs up and restores the CATEnv configuration during install and removal.

### v1.7.1 — 2026-12-27

- 新增 Autodesk Fusion 360 适配：通过原生 navlib 适配层 `TDxNavLib.dll` 读取共享内存并直接驱动视图，取代早期原型插件。
  Added Autodesk Fusion 360 support: the native navlib shim `TDxNavLib.dll` reads Orbi shared memory and drives the view directly, replacing the early prototype add-in.

### v1.7.0 — 2026-12-25

- 支持 Adobe Photoshop 25.0+ 与 Premiere Pro 25.6+：Photoshop 可连续缩放视图；Premiere Pro 可用六轴移动播放头、滚动轨道和缩放时间轴，并可在插件菜单中启用或停用导航。
  Added Adobe Photoshop 25.0+ and Premiere Pro 25.6+ support: Photoshop gets continuous view zoom, while Premiere Pro uses the six axes for playhead movement, track scrolling and timeline zoom, with enable/disable commands in its UXP menu.
- 更新嘉立创 EDA 扩展至 v0.1.24：加载后自动启动导航，自动连接并重连 Orbi Studio，精简连接状态提示。
  Updated the LCEDA Pro extension to v0.1.24 with auto-start, automatic connection/reconnection to Orbi Studio and more concise connection status.

### v1.6.4 — 2026-12-25

- 加入 Photoshop 导航扩展的初始支持，并为 Photoshop、Premiere Pro 增加应用图标与集成入口。
  Added initial Photoshop navigation extension support, with application icons and integration entries for Photoshop and Premiere Pro.

### v1.6.3 — 2026-12-24

- 新增固件更新器：检查 GitHub 固件版本、校验 SHA-256，并通过 USB 烧录固件；修正摇杆姿态轴，改进安装包清理、命令悬停样式与提示气泡位置。
  Added a firmware updater that checks GitHub releases, verifies SHA-256 and flashes over USB; corrected joystick pose axes and improved installer cleanup, command hover styling and tooltip placement.

### v1.6.2 — 2026-12-19

- 优化 Bambu Studio 控制。
  Optimized Bambu Studio control.

### v1.6.1 — 2026-12-19

- 校准所有轴的方向。
  Calibrated the direction of all axes.

### v1.6.0 — 2026-12-19

- 正式支持嘉立创 EDA 专业版。
  Added LCEDA Pro support.

### v1.5.1 — 2026-12-19

- 加入嘉立创 EDA 的 WebSocket 桥接支持。
  Added WebSocket bridge support for LCEDA.

### v1.5.0 — 2026-12-18

- 加入应用集成与 Blender 插件支持。
  Added application integrations and Blender add-on support.

### v1.4.2 — 2026-12-18

- 改进轴预设与配置操作。
  Improved axis presets and configuration operations.

### v1.4.1 — 2026-12-18

- 支持 USB 改配置，可在 USB 与 BLE 之间选择设备并读写配置。
  USB config supported: devices can be selected and configured over USB as well as BLE.

### v1.4.0 — 2026-12-14

- 加入 USB HID 支持。
  Added USB HID support.

### v1.3.1 — 2026-12-11

- 修复 SolidWorks 视角抖动。
  Fixed view shaking in SolidWorks.

### v1.3.0 v1.2.0 v1.2.1 — 2026-12-11

- 界面与设备交互迭代，加入电池电压与电流显示。
  UI and device interaction iterations, including battery voltage and current readout.

### v1.1.0 – v1.1.3 — 2026-12-10

- 首个完整版本后的稳定性迭代：修复 PC 端发送配对窗口命令时 Windows 侧蓝牙提示刷屏，改进连接状态显示。
  Stabilization after the first full release: fixed BLE notification spam on Windows when the PC app sent the pairing-window command; connection status display improved.

### v1.0.0 — 2026-12-09

- Orbi Studio 首个完整版本：设备发现、配置读写、轴调校、按键映射、按应用配置与界面重做。
  First complete Orbi Studio release: device discovery, configuration read/write, axis tuning, key mapping, per-application profiles and the remade interface.

---

## Hardware

### v1.1 — 2026-12

- 主板 v1.1：改变 BOOT 按键位置，固件 `HW_REVISION "Rev1.1"`。
  Main board v1.1: adjusted BOOT button position, reported by firmware as `HW_REVISION "Rev1.1"`.
- 3D 打印件更新，优化按钮手感。
  3D printed enclosure parts updated to improve button feel.

### v1.0 — 2026-10

- 初始硬件版本：主板 + 底板、原理图、Gerber、BOM 与 SolidWorks 建模。
  Initial hardware revision: main board + bottom board, schematics, Gerbers, BOMs and SolidWorks models.

## License

[MIT](LICENSE).
