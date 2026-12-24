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
