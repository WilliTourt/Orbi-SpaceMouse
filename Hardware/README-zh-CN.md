# Orbi 硬件说明

> [ENGLISH](README.md) | [中文](README-zh-CN.md)

Orbi 硬件分为**主板**和**底板**两块板，通过一个 12 针 2.0mm 板对板连接器叠在一起：主板负责磁场感知、主控、灯光和按键；底板负责 USB-C、锂电充电与电源分配。两块板都使用立创 EDA 专业版设计，机械件在 SolidWorks 里建模并导出为 STEP。

<img src="PCB/Imgs/MomBoard/Orbi%20MomBoard%20%20PCB%203D%20Top%20%28Colorized%20Silkscreen%29.png" alt="主板正面" style="width: 65%; height: auto;">

<img src="PCB/Imgs/BottomBoard/Orbi%20BottomBoard%20%20PCB%203D%20Top.png" alt="底板正面" style="width: 65%; height: auto;">

## 目录

- [主要器件](#主要器件)
- [主板：主控与引脚](#主板主控与引脚)
- [磁场感知的几何](#磁场感知的几何)
- [底板：电源与 USB](#底板电源与-usb)
- [灯光与按键](#灯光与按键)
- [机械结构](#机械结构)
- [文件清单](#文件清单)
- [装配](#装配)

## 主要器件

| 位号 | 元件 | 型号 / 规格 | 封装与备注 |
|------|------|-------------|-----------|
| U4 | 主控模组 | ESP32-S3-MINI-1-N8 | 2.4 GHz Wi-Fi / BLE，8 MB Flash，内置天线 |
| U1–U3 | 磁传感器 | TMAG3001A**2**YBGR（TI） | 三轴霍尔传感器，BGA-6，1.3×0.8 mm，I²C |
| RGB1–RGB10 | RGB LED | WS2812B-MINI-V6 | 4 脚 3.5×3.5 mm，单线串联，3.3 V 供电 |
| LED | 状态灯 | 0603 封装单色 LED | 经 330 Ω 电阻接 IO10 |
| KEY1, KEY2 | 用户按键 | TS24CA-H3.8，160 gf | 侧按轻触，主板上 |
| BOOT, RST | 下载 / 复位按键 | SMD 轻触 | 主板上，分别接 ESP_BOOT、ESP_EN |
| UART1 | 调试串口排针 | HDR-TH 4P，1.27 mm | TX、RX、GND、3V3 测试点 |
| U5（底板） | 电源管理 | AXP202 | QFN-48，6.0×6.0 mm，0.4 mm 间距 |
| USB（底板） | USB-C 母座 | TYPE-C 16P，L8.00，3 A | 底板上，仅 USB 2.0 全速信号 + 电源 |
| U1（底板） | ESD 保护 | USBLC6-2SC6 | SOT-23-6，D+/D− 及 VBUS 保护 |
| BAT（底板） | 电池座 | WAFER-PH2.0-2PWZ | 2P 2.0 mm 卧贴，3.7 V LiPo |
| NTC（底板） | 温度检测座 | ZX-SH1.0-2PWT | 1.0 mm 2P，接电池 NTC |
| SWC（底板） | 电源开关 | HX MST22D18G2 | 接 AXP202 PWRON |
| BOTTOM_CONN | 板对板连接器 | PM200-2-06-S-4.3（母）/ 5AKE3-6040-206-D0（公） | 12P，2.0 mm，立贴 |
| R2（底板） | 采样电阻 | 0.03 Ω 1 % | 1206 |
| L1, L2（底板） | 功率电感 | 2.2 µH / 4.7 µH | 2.0×1.6 mm |
| — | 电池 | 803160 LiPo 3.7 V | 2200 mAh，PH2.0 插头 |
| — | 磁铁 | D6×3 mm 钕铁硼 N52 | BOM 列 6 片；模型里每处磁铁为半径 3 mm、厚 6 mm 的圆柱 |

完整清单见 [主板 BOM](BOMs/BOM_Orbi%20V1%20Motherboard_Schematic%20MomBrd._2026-10-09.xlsx) 与 [底板 BOM](BOMs/BOM_Orbi%20V1%20Bottom%20Board_Schematic%20BottomBrd._2026-10-09.xlsx)。

---

## 主板：主控与引脚

<img src="/Imgs/Album/IMG_20261025_210213.jpg" alt="主板" style="width: 65%; height: auto;">

ESP32-S3-MINI-1-N8 模组引脚分配如下：

| 功能 | 引脚 | 连接 |
|------|------|------|
| I²C 总线 A SDA | IO6 | U1、U2 的 SDA，经 2.2 kΩ 上拉 |
| I²C 总线 A SCL | IO7 | U1、U2 的 SCL，经 2.2 kΩ 上拉 |
| I²C 总线 B SDA | IO13 | U3 的 SDA，并经板对板连接器接 AXP202 的 SDA |
| I²C 总线 B SCL | IO12 | U3 的 SCL，并经板对板连接器接 AXP202 的 SCL |
| AXP 中断 | IO8 | AXP_IRQ，经板对板连接器 |
| AXP 电源使能 | IO9 | AXP_PWREN，经板对板连接器 |
| 灯带数据 | IO45 | 330 Ω 串联电阻 → RGB1 的 DIN，10 颗依次级联 |
| 状态灯 | IO10 | LED0603，经 330 Ω 电阻 |
| KEY1 | IO39 | 160 gf 轻触按键，10 kΩ 上拉 |
| KEY2 | IO11 | 160 gf 轻触按键，10 kΩ 上拉 |
| 原生 USB | GPIO19 / GPIO20 | D− / D+，经板对板连接器去 USB-C |
| 调试串口 | TX、RX | 引出到 UART1 1.27 mm 排针 |
| BOOT / RST | GPIO0 / EN | 板上轻触按键，外部复位电路 |

- 灯光、按键、两颗磁传感器都在主板上，电源和 USB 在底板上；两条 I²C 总线分开走线，U1、U2 共用 A，U3 与 AXP202 共用 B。
- 灯带和状态灯由 3V3 轨供电，主板上未见独立升压。
- UART1 排针只在裸板上容易够到，装上外壳后可通过双键 8 秒或配置命令进入 USB 下载模式。

**SB3：用于短接 ESP_EN 和 AXP202 的 PWROK 引脚**，短接与否都行。

---

## 磁场感知的几何

以主板轴线与霍尔平面为原点，单位 mm：

| 传感器 | 位号 | x | y | z |
|--------|------|---|---|---|
| 1 | U1 | −14.289 | 8.25 | 0 |
| 2 | U2 | 14.289 | 8.25 | 0 |
| 3 | U3 | 0 | −16.5 | 0 |

- 三颗传感器排成一个三角形，开口朝上。
- 旋钮支点在 (0, 0, 21.85)，磁铁底面距霍尔平面 5.85 mm。
- 静止时每颗磁铁正好位于对应传感器的正上方；磁铁随旋钮绕支点做刚体运动。固件把整个旋钮当作一个位姿，同时积分三颗磁铁的磁场：每颗磁铁按半径 3 mm、厚 6 mm 的圆柱做面积分（径向 6 段、周向 16 段），预测三颗传感器处的九路磁场分量。
- 每颗磁铁的剩磁 `br` 和极性在标定时由静止读数反推，磁铁材料标称 N52、剩磁约 1450 mT 仅作初值上限参考。
- 机械 3D 模型与 DXF 里的传感器位置、PCB 轮廓配合，见 `3D/SolidWorks/DXF/Orbi_MomPCB Hall Sensor Position.DXF` 和 `Orbi_MomPCB Component Clearance.DXF`。

---

## 底板：电源与 USB

底板是整个设备的电源入口，也是唯一的外部接口所在。

<img src="/Imgs/Album/IMG_20261220_141045.jpg" alt="底板" style="width: 65%; height: auto;">

**USB-C 输入**

- USB-C 16P 只引出 USB 2.0 的 D+/D− 和 VBUS，CC1、CC2 各经 5.1 kΩ 下拉，作为受电设备向主机要 5 V。
- VBUS 经 USBLC6-2SC6 做 ESD 保护后送入 AXP202 的 VBUS；D+/D− 同样经 ESD 保护，经板对板连接器直连 ESP32-S3 的原生 USB 引脚，中间没有 USB 转串口芯片。
- 所以插上 USB-C 后，在主机上出现的是 ESP32-S3 的 USB 外设：固件启用 TinyUSB 时是 Orbi HID；固件把 PHY 交还 USB-Serial-JTAG 时是 ROM 下载口 / 调试串口。

**电池与充电**

- 电池经 PH2.0 座接入 BAT_3V7，直接进 AXP202 的电池端；电池温度经 NTC 座接 AXP202 的 TEMP_SENSE。
- 0.03 Ω 采样电阻与 4.7 µH 电感配合 AXP202 做充电回路与电流测量。
- 固件上电时的电源配置：充电截止 4.20 V，充电电流默认 1400 mA（配置项 `pwr_charge_ma`，范围 300–1800 mA、步进 100 mA），Vhold 4.7 V，Voff 2.8 V，VBUS 限流不限。
- 电源开关接在 AXP202 的 PWRON 上，用来开/关机。

**电源轨**

- AXP202 产生多路 LDO 输出（LDO1–LDO5 各接去耦电容）和一路 DCDC：2.2 µH 电感（L1）输出 3V3，送到主板给 ESP32-S3 模组、三颗传感器、灯带、按键和上拉电阻供电。
- 3V3、GND 与 AXP 的 I²C、IRQ、PWREN 一起走 12 针板对板连接器。

**SB1：当不使用 NTC 时，需要短接**。
**SB2：为 AGND 和 GND 的单点连接**。
**SB3：用于短接 AXP202 的 IPSOUT 和 PWRON 引脚**，推荐短接以获得稳定的配置电平。

---

## 灯光与按键

- **灯带**：10 颗 WS2812B-MINI-V6 首尾级联，每颗 4 脚（VDD、DOUT、VSS、DIN），数据从 IO45 经 330 Ω 电阻进第一颗的 DIN，每颗的 DOUT 接下一颗的 DIN；全部由 3V3 供电。固件里是一个 RMT 驱动的 10 像素灯带，逐像素 8 位 RGB。
- **状态灯**：主板上 0603 单色 LED，经 330 Ω 电阻接 IO10，做板载状态指示，是否点亮可在配置里开关。
- **用户按键**：KEY1、KEY2 为 TS24CA-H3.8 160 gf 侧按轻触，10 kΩ 上拉，按下为低。固件按 15 ms 消抖、350 ms 双击间隔、700 ms 长按判定，每个按键给出单击、双击、长按三种事件；两键同时按住 4 秒打开配对窗口，8 秒进入下载模式。
- **下载与复位按键**：主板上另有 BOOT 与 RST 两颗小轻触，接 ESP_BOOT 与 ESP_EN，用于裸板恢复。

---

## 机械结构

机械件在 SolidWorks 中建模，装配体为 [Orbi Assemble.SLDASM](3D/SolidWorks/Orbi%20Assemble.SLDASM)，导出件在 `3D/STEP and 3MF`。

| 零件（STEP） | 说明 |
|--------------|------|
| `Orbi_BaseShell.STEP` | 底座外壳 |
| `Orbi_BaseCover.STEP` / `Orbi_BaseCover_For3DPrinting.STEP` | 底盖，另有一份专为 3D 打印调整过公差的版本 |
| `Orbi_Joystick.STEP` | 旋钮本体，内藏磁铁 |
| `Orbi_JoystickSpring_0.8Soft.STEP` / `_1.0Normal` / `_1.2Hard` | 三种软硬的复位弹簧（0.8 软 / 1.0 标准 / 1.2 硬） |
| `Orbi_Diffuser.STEP` | 环形柔光罩，把十颗 LED 的光混匀 |
| `Orbi_BaseButton_Loose.STEP` / `_Tight.STEP` | 底座按钮的松 / 紧两种配合 |
| `Orbi_PowerSwitch.STEP` | 电源开关拨钮 |
| `Orbi_BaseAluminumWeight.STEP` | 铝合金配重块，压低重心、增加手感 |

- 外壳、旋钮、柔光罩、按钮均为 3D 打印件；配重块推荐铝合金或黄铜等**非铁磁性**机加工件。
- 整体为柔性机构：旋钮靠弹簧回中，没有机械导轨，复位力由弹簧刚度决定，三档弹簧对应不同的手感。
- 外壳造型参考 3DConnexion SpaceMouse Wireless。
- `3D/SolidWorks/DXF` 里有主板可布板区域、PCB 外形边框、元件限高和霍尔传感器位置，是电路板与外壳配合的依据。

---

## 文件清单

| 路径 | 内容 |
|------|------|
| `PCB/EasyEDA ProDoc/` | 立创 EDA 专业版工程：主板 v1.0 / v1.1（普通丝印与彩色丝印）以及底板工程 |
| `PCB/Gerbers/` | 主板（彩色 / 普通丝印）与底板 v1.0 / v1.1 的制板文件 |
| `PCB/DXF_MomBoard Colorized Silkscreen v1.1_AutoCAD2007.dxf` | 主板彩色丝印 DXF |
| `PCB/Netlist_Schematic_*.tel` | 主板与底板 v1.1 的网表 |
| `PCB/Imgs/` | 主板、底板的原理图截图与 PCB 正反面渲染 |
| `PCB/Orbi PCB Silkscreen Assets/` | 丝印美术素材（ORBI、SPACEMOUSE、mesh、拖拽/旋转/缩放图标） |
| `BOMs/` | 主板与底板 BOM（Excel） |
| `3D/SolidWorks/` | SolidWorks 装配体与零件，含参考封装模型 |
| `3D/STEP and 3MF/` | 导出件：外壳、旋钮、弹簧、柔光罩、配重、开关、按钮以及 `Orbi.3mf` |

在线工程文件（`.epro2`）用立创 EDA 专业版打开；制板直接取 `PCB/Gerbers/` 下最新的 v1.1 压缩包。

---

## 装配

零件的总装详情请见 [装配指南](/Hardware/Assembling%20guide_zh-CN.md)。

- 主板与底板通过 12 针 2.0 mm 板对板连接器对插；底板上的 USB-C 开口、电源开关和电池座朝向由外壳决定。
- 电池用 803160 3.7 V 软包，插头是 PH2.0，装配时注意极性与 NTC 插座。
- 贴片元件以 0402、0603 为主；U1–U3 是 BGA-6 的 TMAG3001，RGB 灯是 3.5×3.5 mm 的 WS2812B-MINI-V6，U5 是 0.4 mm 间距的 QFN-48。
- 当前版本：Rev1.1；固件里的硬件版本宏为 `HW_REVISION "Rev1.1"`，会随状态快照一起上报给 Orbi Studio。主板丝印分彩色与普通两种，Gerber 两套都在。

---

## 相关文档

- [装配指南](Assembling%20guide_zh-CN.md)
- [项目总览](../README-zh-CN.md)
- [固件与软件说明](../MCU%20Software/README-zh-CN.md)
- [Orbi Algorithm 推导笔记](../MCU%20Software/Orbi%20Algorithm)
