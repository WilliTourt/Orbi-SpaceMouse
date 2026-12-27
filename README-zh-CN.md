#

<div align="center">
  <img src="Imgs/Arts/Orbi%20SpaceMouse.png" alt="Title" width="65%">
</div>

> [ENGLISH](README.md) | [中文](README-zh-CN.md)

### Orbi —— 让每个维度都入轨。

**Orbi 是一台用于 CAD 和 3D 视角的六自由度输入设备。**

**观看此视频了解更多：[Bilibili](https://www.bilibili.com/video/BV1WnSczHEm3)** ，或者看一段 [40 秒功能 Demo](/demo.mp4)

**可以直接购买成品或零件包：[Bilibili 商品链接](https://mall.bilibili.com/neul-next/detailuniversal/detail.html?page=detailuniversal_detail&itemsId=43149082&loadingShow=1&noTitleBar=1&msource=merchant_share#noReffer=true)**

**复刻成本：** 约 130 RMB （如使用嘉立创 PCB 免费券）

旋钮下方藏有三颗小磁铁，主板上是三颗 TMAG3001 磁传感器。推、拧、倾斜或提起旋钮，磁场随之变化。ESP32-S3 使用LM算法实时求解位姿，把姿态作为标准的 HID 多轴控制器上报。插上 USB-C 作为有线设备，拔掉则 BLE 有效。

配备有配套的 Windows 软件 Orbi Studio 负责轴调校、灯效控制、按应用切换配置，以及与你真正用来建模的软件宿主对接。

外形受 3DConnexion SpaceMouse Wireless 启发。

| <img src="Imgs/Album/IMG_20261218_170735.png" alt="Orbi" style="width: 65%; height: auto;"> | <img src="Imgs/Album/IMG_20261218_171118.png" alt="Orbi" style="width: 65%; height: auto;"> |
|-|-|

## 特性

- **真正的六自由度：** 旋钮同时给出三个平移轴和三个旋转轴，磁场非接触测量
- **双模连接：** USB HID（FS 250 Hz）与低功耗蓝牙 HID（~125 Hz）。可自动切换，也可手动配置偏好。
- **标准多轴 HID：** 通用桌面 / 多轴控制器，任何认识空间鼠标的三维软件无需驱动即可读取。经过 Orbi Studio 适配的软件则更丝滑。
- **超高精度：** L-M 算法数值迭代，三磁传感器数据解出六位姿。位姿残差完全控制在传感器的背景噪声水平。
- **两个用户自定义按键：** 每个按键可分单击、双击和长按，可配置快捷键、宏等操作。
- **RGB 灯效：** 拥有十颗 WS2812B，多种用户灯效，外加开机、标定、配对、充电、低电量和故障的系统指示。
- **电池供电：** 单节 2200 mAh 锂离子电池，搭载 AXP202 PMIC，充电和 USB 状态同步反映在状态灯上。
- **Orbi Studio 配置软件：** 每轴死区、响应曲线、反向和输出范围；模拟鼠标、快捷键和宏映射；按应用配置；对接宿主软件。**目前仅 Windows 端。**

## 硬件

<img src="Imgs/Scr/Orbi XRay.png" alt="Orbi" style="width: 65%; height: auto;">

<img src="Imgs/Scr/Orbi XRay Top.png" alt="Orbi" style="width: 65%; height: auto;">

| 元件 | 型号 | 说明 |
|------|------|------|
| **主控** | ESP32-S3 | 双核 Xtensa LX7，最高 240 MHz，8 MB Flash，原生 USB-OTG 与低功耗蓝牙 |
| **磁传感器** | 3× TMAG3001 | 三轴霍尔磁传感器，I²C 400 kHz |
| **电源管理** | AXP202 | 锂电充电、电量计、充放电电流、电池电压、USB VBUS 检测 |
| **电池** | 2200 mAh 单节锂离子 | 通过 USB-C 充电 |
| **按键** | 2× 轻触按键 | - |
| **灯光** | 10× WS2812 RGB + 1 颗状态灯 | - |
| **磁铁** | 3× 钕铁硼 N52，Ø6×3mm mm | 压在旋钮里，标称剩磁约 1450 mT |
| **机械** | 柔性机构旋钮 | 外壳零件、柔光罩均为 3D 打印。外加有铝合金配重块 |
| **电路板** | 主板 + 底板 | 立创 EDA 专业版设计；原理图、Gerber、BOM 和彩色丝印文件都在硬件目录里 |

详情请见：[硬件说明文档](/Hardware/README-zh-CN.md)、[组装指南](/Hardware/Assembling%20guide_zh-CN.md)

## 感知与求解

数据流：
```
9 路磁场分量（3 颗传感器 × 3 轴） ->
正解模型：旋钮位姿 (x, y, z, rx, ry, rz) 预测每颗传感器处的磁场 ->
Levenberg–Marquardt、雅可比（有限差分）、阻尼正规方程、Cholesky 求解 ->
位姿更新，λ 随残差调整直到收敛 ->
int16 HID 数值（−350 … +350）
```

从同轴单磁铁的最简推导，到三维磁场模型，再到最终的 LM 求解器，参见原笔记文件： [Orbi Algorithm](MCU%20Software/Orbi%20Algorithm)。

## 固件

架构：

```
MCU Software/Orbi/
├── main/
│   ├── main.cpp            入口
│   ├── syscore/            状态机、RTOS 任务循环、电源管理
│   ├── joystick/           TMAG3001 采样与 LM 求解器
│   ├── link/               HID 报告层、BLE 传输、USB 传输、BLE GAP
│   ├── cfg/                用户配置存储、配置协议、BLE 与 USB 后端
│   └── gpio/               按键与灯效管理
├── components/
│   ├── tmag3001/           磁传感器驱动
│   ├── axp202/             电源管理驱动
│   ├── ws2812/             LED 灯带驱动
│   └── i2c_buspool/        I²C 总线共享
├── partitions.csv          NVS、OTA 数据、PHY 与两个 OTA 应用槽
└── sdkconfig
```

- **ESP-IDF v6.1**，目标 `esp32s3`，C++ 且开启 `-Wall -Wextra -Werror`；ESP TinyUSB 由组件管理器拉取，NimBLE 和 esp_hid 来自 IDF。
- **五个主业务任务和两到三个连接任务**绑在两个核上：KEY、JOY、LED、SYS、HID。BLE 主机跑在核 0 的 `nimble_host`，TinyUSB 跑在核 1。
- **报告格式：** 报告 ID 1，共 13 字节：六个有符号 16 位小端数值（±350），加一字节按键事件（bit 0–2 是 KEY1 的单击/双击/长按，bit 3–5 是 KEY2）。
- **上报节奏：** USB 挂载时 4 ms（250 Hz），BLE 为连接间隔 + 1 ms，都没连时 100 ms。
- **标识：** VID `0x1209`，PID `0x3D01`，产品名 "Orbi SpaceMouse"，序列号为 `ORBI` + 蓝牙 MAC 的 12 位十六进制，bcdDevice 跟随固件版本。
- **版本：** `ORBI_VERSION`、`FW_MAJOR/MINOR/PATCH` 与 `HW_REVISION` 都在 `main/cfg/config.h`。

详细的构建与烧录、主要软件说明请见：[软件说明文档](/MCU%20Software/README-zh-CN.md)

---

## Orbi Studio

Orbi Studio 是 Windows 配套软件，C++ 加 Qt 6 Widgets 与 OpenGL 编写。

| 主页 | 设备配置页 |
| --- | --- |
| <img src="Imgs/Scr/Screenshot 2026-12-20 000041.png" alt="Orbi Studio" style="width: 100%; height: auto;"> | <img src="Imgs/Scr/Screenshot 2026-12-20 000411.png" alt="Orbi Studio" style="width: 100%; height: auto;"> |
| 设置页 | 轴配置 |
| <img src="Imgs/Scr/Screenshot 2026-12-20 000506.png" alt="Orbi Studio" style="width: 100%; height: auto;"> | <img src="Imgs/Scr/Screenshot 2026-12-20 000642.png" alt="Orbi Studio" style="width: 100%; height: auto;"> |
| 灯效配置 | 按键配置 |
| <img src="Imgs/Scr/Screenshot 2026-12-20 000751.png" alt="Orbi Studio" style="width: 100%; height: auto;"> | <img src="Imgs/Scr/Screenshot 2026-12-20 000814.png" alt="Orbi Studio" style="width: 100%; height: auto;"> |

- **设备配置：** 通过 BLE 或 USB 读写配置，显示固件版本、硬件版本、序列号，以及实时电量、两路电流、解算残差、连接间隔、报告频率、按键事件、灯光状态和磁场标定值等等状态
- **轴调校：** 每轴死区、响应灵敏度、方向，输出范围。
- **映射：** 把处理后的轴和按键事件变成鼠标移动、滚轮、按键、拖拽和按时间排序的宏。
- **按应用配置：** 用前台进程名和窗口标题匹配规则，进入某个应用就套用对应配置。
- **桌面集成** · [Orbi Studio v1.7.1 支持的软件](SUPPORTED_SOFTWARE.md)
  - **Blender：** “Orbi 3D Mouse” 插件通过共享内存接收处理后的六轴。
  - **嘉立创 EDA 专业版：** 扩展通过本机 WebSocket 桥连上 OrbiStudio，平移、缩放和旋转原理图、PCB 与三维预览。
  - **SolidWorks：** COM 专用插件。
  - **navlib：** 一层垫片，把 Orbi 作为 3Dconnexion navlib 设备暴露给支持该接口的应用（如 **KiCad**）。
  - 其他键鼠模拟，如 **Bambu Studio**。

### 构建

需要：Windows、Qt 6（Widgets、OpenGL、OpenGLWidgets、Concurrent、Network）、MSVC 2022，带 CMake 和 Ninja。

```bat
cd "PC Software"
build.cmd
```

产物是 `build\Orbi Studio.exe`。`installer\`、`release.cmd` 和 `register-tdx.cmd` 是打包和 navlib 注册用的辅助脚本。

## 如何使用

1. **充电并开机：** 接上 USB-C。LED 播放开机动画，状态灯跟着状态走，每次启动会顺便校准测量磁铁的磁场。
2. **标定：** 设备会要求旋钮静止；自动捕获磁铁强度和零位姿态。残差在 0.2~0.4 左右说明模型吻合很好。
3. **用 USB：** 插线，Windows 直接枚举出 HID 设备；转动旋钮就是 250 Hz 的六轴报告流。**FW v1.1.6 注意：开机后会有一声断开连接的提示声，实则是 ESP32 的 Serial-JTAG断连声。USB HID 连接是正常的。**
4. **用蓝牙：** 拔线。设备以 “Orbi SpaceMouse” 广播，从系统蓝牙设置配对。配对窗口保持配置里设定的时长。目前暂时只支持记住一个主机。通过 Orbi Studio 或双键按住 4 秒可打开配对窗口。
5. **Orbi Studio 调参：** 调死区、曲线、方向和输出比例；改动配置写回设备并保存到 NVS。
6. **配对与恢复：** 双键按住 4 秒打开配对窗口，8 秒重启进入 ROM 的 USB 固件下载模式。

### 状态指示

- **外圈 10 颗 LED** 显示当前状态效果：开机、标定、配对、就绪（用户效果）、充电、低电量或错误。(Docs TODO: List a effect table.)
- **Orbi Studio 界面** 列出状态、灯效、电量、电流、残差、连接间隔和六轴读数。

## 仓库结构

```
Orbi-SpaceMouse/
├── Hardware/
│   ├── PCB/            立创 EDA 专业版工程、Gerber、DXF、网表、丝印素材
│   ├── BOMs/           主板与底板 BOM
│   └── 3D/             STEP 与 3MF 模型、SolidWorks 零件
├── MCU Software/
│   ├── Orbi/           ESP-IDF 固件
│   └── Orbi Algorithm/ 磁场模型与求解器推导笔记
├── PC Software/        Orbi Studio
└── LICENSE             MIT
```

### 其他文档

- [项目总览](README-zh-CN.md)
- [硬件说明](Hardware/README-zh-CN.md)
- [Orbi Algorithm 推导笔记](MCU%20Software/Orbi%20Algorithm)
- [更新日志](CHANGELOG.md)
- [待办事项](TODOs.md)

## 致谢

- **固件：** Espressif 的 ESP-IDF、ESP TinyUSB 和 NimBLE。
- **上位机：** Qt 6；Windows Runtime 的 GATT API；Windows HID 类 API。
- **USB 标识：** VID `0x1209` 来自 [pid.codes](https://pid.codes)。
- **设计文件：** 立创 EDA 专业版；SolidWorks。

### 参考的项目

- [sb-ocr / cad-mouse-mk2](https://github.com/sb-ocr/cad-mouse-mk2)
- [spoter368 / os3m-software](https://github.com/spoter368/os3m-software)
- [AndunHH / spacemouse](https://github.com/AndunHH/spacemouse)

---

## 许可证

[MIT](LICENSE)
