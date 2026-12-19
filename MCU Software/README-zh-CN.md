# Orbi 固件说明

> [ENGLISH](README.md) | [中文](README-zh-CN.md)

本文档说明 Orbi 固件的软件结构，包括任务模型、磁场解算、HID 上报、USB 与 BLE 两条传输、配置协议、灯效与电源管理，以及构建、烧录和恢复方法。上位机 Orbi Studio 见仓库根的 [README](../README-zh-CN.md)。

## 1. 环境与构建

| 项 | 值 |
|---|---|
| 框架 | ESP-IDF v6.1 |
| 目标 | `esp32s3`，8 MB Flash |
| 语言 | C++（`-Wall -Wextra -Werror`，C++26） |
| 组件 | 自写：`tmag3001`、`axp202`、`ws2812`、`i2c_buspool`；来自 IDF：NimBLE、esp_hid；组件管理器：`espressif/esp_tinyusb` ^3.0.1 |
| sdkconfig | TinyUSB HID 数量 1，NimBLE 开启，**FW v1.1.6 CDC 与 DFU 暂时关闭，在更新计划中。** |

```powershell
cd "MCU Software/Orbi"
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

串口输出走 UART0。USB-C 接的是 S3 的原生 USB：TinyUSB 装上后它就是 HID 设备，串口目前（FW v1.1.6）只能在裸板的 UART1 排针上看。

**分区表**（`partitions.csv`，应用镜像在 8 MB Flash 中）：

| 分区 | 偏移 | 长度 | 用途 |
|---|---|---|---|
| nvs | 0x9000 | 0x6000 | 配置、蓝牙绑定 |
| otadata | 0xf000 | 0x2000 | OTA 启动指针 |
| phy_init | 0x11000 | 0x1000 | 射频校准 |
| ota_0 | 0x20000 | 0x180000 | 应用（串口烧录取这里） |
| ota_1 | 0x1a0000 | 0x180000 | 第二应用槽 |

## 2. 目录结构

```
MCU Software/Orbi/
├── main/
│   ├── main.cpp              app_main，测试例程（ORBI_TEST）
│   ├── syscore/
│   │   ├── sys.cpp/.h        Sys 单例：状态机、五个业务循环、传输切换
│   │   ├── tasks.cpp/.h      任务创建、栈与优先级常量
│   │   └── pwr.cpp/.h        AXP202 封装：中断、电量、事件
│   ├── joystick/
│   │   ├── joystick.cpp/.h   采样与标定流程
│   │   └── motion.cpp/.h     磁场正模型与 L-M 求解器
│   ├── link/
│   │   ├── hid.cpp/.h        公共层：报告缓冲、坐标换算、路由
│   │   ├── ble_hid.cpp/.h    BLE 传输、绑定、配对窗口、连接参数
│   │   ├── usb_hid.cpp/.h    USB 描述符与 TinyUSB 传输
│   │   └── esp_hid_gap.c/.h  BLE GAP 胶水（IDF 示例改写）
│   ├── cfg/
│   │   ├── config.cpp/.h     UserConfig 定义与 NVS 存储
│   │   ├── cfg_rw.cpp/.h     配置协议核心（与传输无关）
│   │   ├── cfg_ble.cpp/.h    BLE GATT 配置服务
│   │   └── cfg_usb.cpp/.h    USB 特征报告配置通道
│   └── gpio/
│       ├── key.cpp/.h        按键消抖与手势
│       └── led.cpp/.h        WS2812 灯效引擎
├── components/
│   ├── tmag3001/             TMAG3001 I²C 驱动
│   ├── axp202/               AXP202 寄存器驱动
│   ├── ws2812/               RMT WS2812 驱动
│   └── i2c_buspool/          I²C 总线共享与设备登记
├── partitions.csv
└── sdkconfig
```

## 3. 启动与状态机

```
app_main
  └─ Sys::start()
       1. 读配置（NVS → UserConfig）
       2. 初始化灯效、电源（AXP202）、按键、摇杆传感器
       3. 自检 → 进入 Calibrating，摇杆任务开始标定
       4. 启动 HID：按配置选择 BLE（默认）或 USB
       5. tasks::start()：创建 KEY / JOY / HID / LED / SYS 五个任务
```

状态定义在 `Sys::State`：

| 状态 | 含义 | 状态灯效 |
|---|---|---|
| Boot | 上电启动，播放开机动画 | 开机事件（彩虹扫过） |
| SelfTest | 外设自检 | Idle 呼吸 |
| Calibrating | 标定中，摇杆需静止 | 蓝色闪烁 |
| Idle | 无主机，等待连接 | 极暗呼吸 |
| Pairing | 配对窗口打开 | 配对灯效 |
| Running | 主机就绪（BLE 已加密或 USB 已挂载） | 用户效果（就绪） |
| Fault | 故障 | 红色快闪 |

- `Running` 的进入条件：`BleHid::isEncrypted() || UsbHid::isMounted()`；两者都不成立时回到 `Idle`。
- 配对窗口只在 BLE 下有意义。USB 已挂载时，`OpenPairing` 命令返回 `BadState`。

---

## 4. 任务模型

| 任务 | 入口 | 核 | 优先级 | 栈（字节） | 职责 |
|---|---|---|---|---|---|
| KEY | `Sys::keyLoop` | 0 | 2 | 3072 | 按键事件、组合键（配对窗口 / 下载模式） |
| JOY | `Sys::joyLoop` | 0 | 4 | 6144 | 每 4 ms 采样，驱动 `Joystick::update()`，产出位姿 |
| LED | `Sys::ledLoop` | 0 | 1 | 3072 | 刷新 WS2812 帧 |
| HID | `Sys::hidLoop` | 1 | 2 | 3072 | 取最新位姿、发报告、处理电池值与传输切换 |
| SYS | `Sys::sysLoop` | 1 | 3 | 4096 | 主状态机、消息分发、电源轮询、`CfgBle::update()` |
| pwr_irq | `PWR::_irqTask` | 不限 | 3 | 1536 | 等待 AXP202 中断，转成事件 |
| nimble_host | `nimble_port_run` | 0 | 最高-4 | 4096 | BLE 协议栈，全部 GATT 回调 |
| tinyusb_device | esp_tinyusb | 1 | 5 | 4096 | USB 协议栈，`tud_*` 回调 |

- 任务间通过 FreeRTOS 队列（消息、位姿、电池）与任务通知（按键位、切换位）通信，暂时没有用互斥锁（FW v1.1.6）。
- `hidLoop` 的周期：USB 挂载 4 ms；BLE 连接为连接间隔 + 1 ms；无连接 100 ms。
- `CfgRW` 会被 SYS 任务、`nimble_host` 和 `tinyusb_device` 三个任务访问，目前未加锁（见第 11 节）。

---

## 5. 采样、标定与解算

### 5.1 采样

`Joystick` 持有三颗 TMAG3001，分别挂在两条 I²C 总线上。每 4 ms（250 Hz）读一次，得到 3 颗传感器 × 3 轴 = 9 个磁场分量（单位 mT）。

### 5.2 磁场模型

`Motion` 用旋钮的六维位姿 `(x, y, z, rx, ry, rz)` 描述它：

- 旋钮绕支点 (0, 0, 21.85) mm 旋转，再做整体平移。
- 每颗磁铁静止时位于对应传感器正上方 5.85 mm 处，随旋钮做刚体运动。
- 每颗磁铁当作半径 3 mm、厚 6 mm 的圆柱，端面 Z 轴方向的磁荷面做面积分：径向 6 段、周向 16 段，逐点算到传感器的矢量差，得到该磁铁在该传感器处的磁感应强度。
- 三颗磁铁的贡献线性叠加，得到 9 路预测值；每颗磁铁的剩磁 `br` 和极性单独参与运算。

笔记见 [Orbi Algorithm](Orbi%20Algorithm)。

### 5.3 标定

`Joystick::calibrate()` 是阻塞流程，期间 `hidLoop` 仍在发送报告但状态为 Calibrating：

1. 采集静止读数，要求磁场峰峰值低于阈值。
2. 对每颗传感器用静止时的 `bz` 反算该磁铁的剩磁 `br`（假设磁铁正对传感器）；顶面磁荷模型，`br` 反映实际充磁强度。
3. 求解静止零位：`Motion::update()` 持续解算，连续若干帧位姿变化小于阈值即认为静止，记录为零点。超时 10 秒、需要连续 10 个安静样本。
4. 标定结果（`calib_valid`、`calib_br[3]`、`calib_pose_zero[6]`）写入配置并上报给 PC。

如果标定时旋钮本身是歪的，`bz` 会偏小，`br` 跟着偏，之后解算残差会一直偏高。所以标定时必须让摇杆自然平放在零位。

### 5.4 L-M 求解器

每帧调用一次 `Motion::update()`：

```
输入：9 路磁场测量值 b_meas
初始：上一帧位姿
循环（最多 9 次，直到代价变化小于 DEADZONE = 1.0）：
  1. 在当前位置计算正模型 b_predict，得到残差 6 目标向量
  2. 有限差分求雅可比 9×6（平移步长 0.01 mm，旋转步长 0.001 rad）
  3. 构造 JᵀJ + λI，右端 −Jᵀr
  4. Cholesky 解 6×6 方程得到增量 delta
  5. 试更新：若残差下降则接受并 λ /= 3，否则 λ × 3 重试
       λ 范围 0.0005 ~ 30
输出：位姿增量，累加到 _joystick_pose
```

- **残差** 定义为测量值与预测值之差的范数归一化量：静止约 0.3–0.4，运动时 1–3，大于 10 说明模型不匹配（比如磁铁松动、标定错误）。
- **减速保护**：当残差低于 0.8（读数已经被模型很好解释）时，每 160 ms 才允许再走一步、每步最多 0.025 mm / rad，避免静止时噪声让输出抖动。
- **零点** 在 `begin()` / `calibrate()` 时记录，`update()` 输出的是相对零点的位姿。标定后还有自动零点捕获：摇杆静置时在 `Motion::update()` 里自行重新记录零点，10 秒内不稳则超时放弃。

### 5.5 归一化

`HID::setPose()` 对每个轴做：

```
|v| < deadzone → 0
否则 out = 350 × (|v| − deadzone) / (full_scale − deadzone)，限幅 ±350
按 invert_mask 取反
```

默认死区：平移 0.060 mm、旋转 0.0075 rad；满量程：1.5 mm、0.14 rad；取反掩码默认 `0x36`。这些都在 `UserConfig` 里，可由 PC 修改。

---

## 6. HID 报告

`HID` 是两条传输共用的报告层，只持有 `pose[6]` 和 `buttons`。

**报告描述符**（`link/hid.h`，`hid_report::MAP`，BLE 与 USB 共用同一份）：

| 报告 | ID | 内容 |
|---|---|---|
| 输入 | 1 | 6× int16（X, Y, Z, Rx, Ry, Rz）+ 8 个按键位 |
| 特征 | 2 | 63 字节，厂商自定义用途页 0xFF00，用于 USB 配置 |

输入报告 13 字节，主机侧缓冲区 14 字节（含 ID）。发送前 `HID::sendReport()` 把六个轴按小端打包，附上按键字节，然后把按键清零——按键是一次性事件。

按键位：

| 位 | 事件 |
|---|---|
| 0 / 1 / 2 | KEY1 单击 / 双击 / 长按 |
| 3 / 4 / 5 | KEY2 单击 / 双击 / 长按 |
| 6 / 7 | 保留 |

逻辑范围 ±350，复位 0。厂商用途页 0x01、用途 0x08（多轴控制器），Blender 等软件可直接识别。

**发送节奏**：`hidLoop` 用 `vTaskDelayUntil` 定速。USB 下取 `JOY_PERIOD_MS`（4 ms，250 Hz）；BLE 下取连接间隔 + 1 ms；无连接 100 ms。两个传输只有一个在发：`_trans_type` 决定路由。

---

## 7. 传输

### 7.1 BLE（`BleHid`）

- NimBLE + esp_hid，设备类型 BLE HID。名称取配置 `hid_device_name`（最多 16 字节，不带结束符），默认 "Orbi SpaceMouse"。
- 广播、配对：Just Works（无 IO Capability），LE Secure Connections 开启，绑定开启。首次连接后主机绑定；再次连接需加密，加密完成才认为主机可用。
- 序列号 `ORBI` + 蓝牙 MAC 12 位十六进制，写入 DIS 服务，同时写入硬件版本 `HW_REVISION`（由 `ble_svc_dis_hardware_revision_set` 设置）。电量走 BAS 服务，`setBattery()` 仅在 BLE 下有效。
- 连接后主动请求更快连接参数：先 7.5 ms，主机不接受 3 秒后试 11.25 ms，再不行就接受主机给的间隔；监督超时 400（4 s）。
- 配对窗口：`beginPairing()` 记录当时已绑定的主机为"屏蔽名单"，窗口内拒绝它们连接，避免已绑定的旧主机抢占；窗口内新主机加密成功后删除其它绑定。`clearAllBonds()` 清所有绑定并停止广播，直到再次打开配对窗口。
- 未加密连接超时：`link_encrypt_timeout_ms`（默认 5000），超时断开。
- **只记住一个主机**：配对完成后只保留最新绑定。
- `BleHid::end()` 是逻辑挂起：停广播、断开连接、拒绝新连接；协议栈内存不释放（IDF 的 `esp_hidd_dev_deinit()` 与 `esp_nimble_deinit()` 会各自调用一次 `ble_gatts_stop()`，第二次会崩）。`begin()` 在已初始化时只清除挂起标志并重新广播。

### 7.2 USB（`UsbHid`）

- esp_tinyusb（TinyUSB）。设备描述符、配置描述符、接口描述符、HID 描述符、端点描述符、字符串表都在 `link/usb_hid.h` 里以 packed 结构体 + 默认成员初始化写成，按偏移直接拼成字节流交给 TinyUSB。

| 描述符 | 内容 |
|---|---|
| 设备 | bLength 18，bcdUSB 2.00，类 0，bMaxPacketSize0 64，VID 0x1209，PID 0x3D01，bcdDevice = 版本，iManufacturer 1 / iProduct 2 / iSerial 3 |
| 配置 | wTotalLength 34，1 个接口，自供电（0xC0），150 mA（0x4B×2） |
| 接口 | 类 3（HID），子类 0，协议 0，1 个端点 |
| HID | bcdHID 1.11，1 个下级描述符：类型 0x22，长度 `hid_report::REPORT_MAP_SIZE`（67） |
| 端点 | 0x81 IN，中断，16 字节，bInterval 1 ms |
| 字符串 | 0：英文 0x0409；1：厂商；2：产品；3：`ORBI` + MAC |

- `CFG_TUD_HID_EP_BUFSIZE` 默认 64 字节，包含 Report ID；特征报告数据因此定为 63 字节，Windows 侧 `FeatureReportByteLength = 64`。
- 挂载/卸载由 `cfg.event_cb` 的 `TINYUSB_EVENT_ATTACHED / DETACHED` 通知；只有 `_mounted` 为真才允许 `tud_hid_report(1, ...)`。
- 数据走 `tud_hid_report(1, buf, 13)`；配置走 `tud_hid_get_report_cb` / `tud_hid_set_report_cb`（见第 9.4 节）。
- 进入下载模式前，`Sys::enterUsbDownload()` 先卸载 TinyUSB，再用 `usb_new_phy(USB_PHY_CTRL_SERIAL_JTAG, USB_PHY_TARGET_INT)` 把共享 PHY 交还 USB-Serial-JTAG，然后置 `RTC_CNTL_FORCE_DOWNLOAD_BOOT` 并复位。不交还的话 ROM 下载模式在 Windows 上会显示"无法识别的 USB 设备"。

### 7.3 切换策略

```
开机：按配置 hid_transport 选初始传输（==2 用 USB，否则 BLE）
插入 USB（AXP202 VBUS 事件）：
    _hid.begin(Usb)            装 TinyUSB，报告路由改 USB
    BleHid::end()              断开 BLE、停广播、挂起
拔出 USB：
    _hid.end(Usb)              卸 TinyUSB，路由回 BLE
    _hid.begin(Ble)            恢复广播
```

切换在 `hidLoop` 中完成，由 `Sys::sysLoop()` 根据电源事件发任务通知。

---

## 8. 配置系统（NVS）

`UserConfig` 固定 108 字节，字段顺序即存储顺序，改动必须提升 `Config::CFG_VERSION`（当前 7）。

| 组 | 字段 | 默认 | 说明 |
|---|---|---|---|
| 摇杆 | `joystick_deadzone_mm` / `_rad` | 0.060 / 0.0075 | 每轴死区 |
| | `joystick_full_scale_mm` / `_rad` | 1.5 / 0.14 | 满量程 |
| | `joystick_invert_mask` | 0x36 | bit0–2 平移，bit3–5 旋转 |
| 灯光 | `led_enabled` / `led_brightness` | true / 30 | 开关、亮度百分比 |
| | `led_gamma` | 1.70 | 类 sRGB 响应 |
| | `led_wb[3]` | 227, 255, 145 | 每通道增益 |
| | `led_color_plain` | 0x22ECDB | 单色效果颜色 |
| | `led_joystick_effect` | 0 | 0–6 七种用户效果 |
| | `led_key_enabled` / `led_key_mask` / `led_key_flash_ms` / `led_color_key` | true / 3 / 500 / 0xFFFFFF | 按键闪光 |
| | `led_builtin_led` | false | 板载状态灯 |
| 链路 | `hid_transport` | 0 | 0 自动、1 仅 BLE、2 仅 USB（仅开机选择用） |
| | `hid_device_name[16]` | "Orbi SpaceMouse" | BLE 广播名，不带结束符 |
| 行为 | `pairing_window_s` | 60 | 配对窗口秒数 |
| | `link_encrypt_timeout_ms` | 5000 | 未加密链路超时 |
| 电池 | `pwr_charge_ma` | 1400 | 300–1800，步进 100 |
| 标定 | `calib_valid` / `calib_br[3]` / `calib_pose_zero[6]` | — | 标定结果，PC 只读 |

存储：NVS 命名空间 `orbi`，键 `user_cfg`。`Config::load()` 校验 magic `ORBI` 与版本，不符则回退默认；`save()` 写回整块。`reset()` 把 magic、version、保留位、默认配置一起填好。

---

## 9. 配置协议（`CfgRW`）

协议核心与传输无关：`CfgRW` 负责打包、校验、执行命令、刷新状态；`CfgBle` 与 `CfgUsb` 只做收发。

### 9.1 配置 blob（120 字节）

| 偏移 | 长度 | 内容 |
|---|---|---|
| 0 | 4 | 魔数 `0x4942524F`（线序 `'ORBI'`） |
| 4 | 2 | 协议版本 `CFG_VERSION − 6`（当前 1） |
| 6 | 2 | 负载长度 108 |
| 8 | 2 | 保留 |
| 10 | 108 | `UserConfig` |
| 118 | 2 | CRC-16/CCITT-FALSE（前 118 字节） |

- `readBlobChunk(offset, out, max)`：每次先用当前内存配置重建快照并重算 CRC，再拷出请求的片段。
- `writeChunk(offset, data, len, complete)`：偏移必须等于已收字节数，越界或乱序则清零重来；收到第 120 字节时调用 `_applyBlob()` 校验并应用。
- `_applyBlob()` 依次检查魔数、版本、长度、CRC；全过则拷进 `UserConfig`、写 NVS、`Sys::applyUserConfig()` 让新配置生效。任何失败只写日志并返回 false。

### 9.2 命令

| 码 | 命令 | 参数 | 作用 |
|---|---|---|---|
| 0x01 | GetConfig | — | 回 `Ok` 后由传输层发出 blob（BLE notify / USB 主机分段读） |
| 0x02 | ResetDefault | — | 恢复默认、保存、应用 |
| 0x03 | Save | — | 把当前内存配置存入 NVS |
| 0x04 | Recalibrate | — | 摇杆需静止；忙时返回 Busy |
| 0x05 | OpenPairing | u16 秒（0=60） | 打开 BLE 配对窗口；USB 已挂载时返回 BadState |
| 0x06 | ClearBonds | — | 清除全部绑定；USB 已挂载时返回 BadState |
| 0x07 | Reboot | — | 应答发出后延时 100 ms 重启 |
| 0x08 | EnterDownload | — | 应答发出后延时 100 ms 进入 ROM USB 下载模式 |

结果码：`0x00` Ok，`0x01` UnknownCmd，`0x02` BadLength，`0x03` BadCrc，`0x04` BadVersion，`0x05` Busy，`0x06` NotEncrypted，`0x07` BadState。

`runPending()` 处理 0x07 / 0x08：命令只登记待办，传输层发完应答后再执行，避免应答来不及发出。

### 9.3 BLE 通道（`CfgBle`）

服务 UUID `4F524249-4346-4701-8000-000000000001`，特征前缀相同，末字节 02–06：

| 特征 | UUID 末字节 | 属性 | 内容 |
|---|---|---|---|
| CFG | 02 | 读 + notify（读需加密） | 120 字节 blob；读只返回首片段，完整读取用 GetConfig |
| CFG_WRITE | 03 | 写（需加密） | 分片：`[偏移 u16][数据]` |
| CMD | 04 | 写（需加密） | 1 字节命令，或命令 + 参数 |
| CMD_RESP | 05 | 读 + notify | 2 字节 `{命令, 结果}`，读回上一次结果 |
| STATUS | 06 | 读 + notify | 32 字节状态快照 |

- blob 分片大小按连接 MTU：`chunk = MTU − 3 − 2`，MTU 默认 247。
- CFG_WRITE 收满 120 字节后，设备在 CMD_RESP 上 notify `[0x03, 结果]`：第一字节固定是 `Save` 的编号 0x03，第二字节 0 成功、3 失败（`BadCrc` 实际上是"任一校验失败"）。
- 0x03 Save 命令则只回 `[0x03, 0x00]`。
- 注意区分：命令应答的第一字节是主机发来的命令码，只有自动保存回执的第一字节固定是 `0x03`；结果永远在第二字节。
- `CfgBle::update()` 由 SYS 任务每秒调用，刷新快照并在有订阅者时 notify STATUS；未订阅则只更新不发。

### 9.4 USB 通道（`CfgUsb`）

Feature Report ID 2，请求与应答均为 63 字节数据（Windows 侧加 ID 共 64）。交互方式：`SET_REPORT` 写请求，紧接着 `GET_REPORT` 读应答；设备把应答暂存在 `_host_reply[63]`。

请求：

| 首字节 | 请求 | 格式 |
|---|---|---|
| 0x01 | 读配置 | `[0x01][偏移 u16]` |
| 0x02 | 写配置 | `[0x02][偏移 u16][数据 ≤60]` |
| 0x03 | 命令 | `[0x03][命令码][参数…]`（命令码同 9.2） |
| 0x04 | 读状态 | `[0x04]` |

应答：

| 首字节 | 应答 | 内容 |
|---|---|---|
| 0x81 | 配置数据 | `[0x81][偏移 u16][数据 ≤60]` |
| 0x82 | 操作结果 | `[0x82][请求码或命令码][0 成功 / 1 失败]` |
| 0x83 | 状态 | `[0x83][32 字节状态]` |
| 0x8F | 错误 | `[0x8F][原因：1 空包 2 长度不足 3 未知请求]` |

- 配置分两包：偏移 0 与 60，每包 60 字节。第一包成功只表示收下；第二包返回 0 才表示 CRC 校验通过并已应用、保存。
- 写失败统一回结果 1（不细分原因，原因见设备日志）。读/写/命令/状态四类全部走同一个特征报告。
- `CfgUsb::send()` 拷完应答后调用 `runPending()`，重启类命令在这里生效。

### 9.5 状态快照（32 字节）

| 偏移 | 长度 | 内容 |
|---|---|---|
| 0–2 | 3 | 固件版本 major / minor / patch |
| 3 | 1 | `Sys::State` 枚举值 |
| 4 | 1 | 状态灯效 |
| 5 | 1 | 用户摇杆灯效 |
| 6 | 1 | flags |
| 7 | 1 | 配对窗口剩余秒 |
| 8–9 | 2 | 运行时间（分钟） |
| 10–13 | 4 | 解算残差 float |
| 14 | 1 | BLE 连接间隔 ms，0 为无连接 |
| 15 | 1 | 当前报告周期 ms |
| 16–17 | 2 | 充电电流 mA |
| 18–19 | 2 | 放电电流 mA |
| 20–21 | 2 | 电池电压 mV |
| 22 | 1 | 电量百分比 0–100 |
| 23–31 | 9 | 硬件版本 ASCII，如 `Rev1.1`，零填充 |

flags：bit0 USB 插入；bit1 充电中；bit2 BLE 已加密；bit3 标定有效；bit4 配对窗口打开；bit5 BLE 已订阅；bit6 已充满；bit7 USB 已挂载。

`refreshStatus()` 有 1 秒节流：无论 BLE 推送还是 USB 轮询，最快每秒刷新一次。

---

## 10. 灯光、按键、电源

### 10.1 灯效引擎

- 输出：IO45 → 10 颗 WS2812B，RMT 驱动，每颗 24 位 GRB。
- 用户效果 7 种：常亮单色、单色呼吸、单色呼吸波、静态彩虹、旋转彩虹、单色跟随倾斜、彩虹跟随倾斜。
- 系统状态效果：Off、Idle（极暗呼吸）、Pairing、ReadyUsrEffect（就绪，使用用户效果）、Calibrating（蓝闪）、LowBattery（琥珀脉冲）、Charging（绿呼吸）、Error（红快闪）。
- 短事件：Boot（彩虹扫过）、PairDone、PairFail，优先级高于背景效果。
- 按键闪光、倾斜跟手；`led_gamma`、`led_brightness`、`led_wb`、`led_color_*` 可配。
- 充电指示仅在真正充电时显示 Charging，避免充电器空闲时误报。

### 10.2 按键

- `Key` 类：15 ms 消抖，350 ms 双击间隔，700 ms 长按。每个按键输出单击 / 双击 / 长按。
- 事件以任务通知位发给 `hidLoop`，打包进报告按键字节。
- 组合：双键同时按住 4 秒打开配对窗口，8 秒进下载模式。

### 10.3 电源管理

- `PWR` 封装 AXP202：中断引脚 IO8，`_irqTask` 等待中断，锁存 `usb_plugged / usb_unplugged / low_battery` 等事件。
- `begin()` 配置：充电截止 4.20 V，充电电流 `pwr_charge_ma`（默认 1400 mA），VBUS 限流不限，Vhold 4.7 V，Voff 2.8 V。
- `update()` 读电压、充放电电流、电量百分比、充电 / 充满状态；SYS 每秒轮询一次，变化时通过队列发给 HID 更新 BLE 电量。
- 状态灯按电量与充电状态切换（低电量、充电、充满后回到用户效果）。

---

## 11. 调试、已知限制与恢复

### 调试开关

`main/cfg/config.h`：

```c
#define ORBI_DEBUGGING 0   // 0 = 正常固件，1 = 测试（配合 main.cpp 的 ORBI_TEST）
```

- 为 0 时：SYS、LED、JOY、BLE、USB、CFG（BLE/RW/USB）各模块的日志宏都定义为空操作，运行日志在编译期消失；`main.cpp` 的测试例程不编译；`sys.h` 里的统计计数器不占空间。
- 为 1 时：启用上述日志与测试。`ORBI_TEST` 取值 1–5 分别跑按键、灯效、电源、伽马、综合测试。
- `link/esp_hid_gap.c` 是 IDF 示例代码，日志未包裹。

### 已知限制

| 项 | 说明 |
|---|---|
| 配置通道并发 | `CfgRW` 被 SYS、`nimble_host`、`tinyusb_device` 访问，无锁；`_blob`/`_status` 理论上可能读到重建中的中间态 |
| BLE 只记一个主机 | 新主机配对成功后删除其他绑定 |
| BLE 报告描述符 | 与 USB 共用，因此 BLE 端也声明了 Feature 报告 2（未在 BLE 上处理） |
| Windows HID 集合 | 同一设备可能出现两个集合（`HID-compliant device` 与 `Orbi SpaceMouse`），只有产品名那个能读到数据 |
| 标定前提 | 必须让摇杆在零位静止，否则 `br` 反算偏差导致残差偏高 |
| `hid_transport` | 只在开机选择初始传输；之后的插拔由 VBUS 事件自动切换，不读该配置 |
| BLE `end()` | 只挂起不释放协议栈（双重 `ble_gatts_stop()` 会崩） |

### 恢复

- **USB 下载模式**：双键长按 8 秒，或使用上位机下载模式命令（0x08）。固件卸载 TinyUSB、把 PHY 交还 USB-Serial-JTAG、置强制下载位并复位；主机出现 ROM 的 USB 串口后用 `idf.py -p COMx flash` 烧录。
- **进入下载模式后**，ROM 的 USB 串口与 TinyUSB 共用同一物理口，一次只能用其中一个。
- **FW v1.1.6 提示**：开机后主机可能播一声"设备断开"，那是 USB-Serial-JTAG 被 TinyUSB 接管时串口消失的声音，USB HID 本身工作正常。
- **裸板恢复**：主板上 BOOT / RST 按键可直接进入下载模式；也可接 UART1 排针（TX/RX/GND/3V3）看日志。

## 其他文档

- [项目总览](../README-zh-CN.md)
- [硬件说明](../Hardware/README-zh-CN.md)
- [Orbi Algorithm 推导笔记](Orbi%20Algorithm)
