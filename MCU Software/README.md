# Orbi Firmware

> [ENGLISH](README.md) | [中文](README-zh-CN.md)

This document describes the Orbi firmware (ESP-IDF, ESP32-S3): task model, magnetic solver, HID reporting, the USB and BLE transports, the configuration protocol, lighting and power management, and how to build, flash and recover the device. The PC application, Orbi Studio, is covered in the repository [README](../README.md).

---

## 1. Environment and build

| Item | Value |
|------|-------|
| Framework | ESP-IDF v6.1 |
| Target | `esp32s3`, 8 MB flash |
| Language | C++ (`-Wall -Wextra -Werror`, C++26) |
| Components | Own: `tmag3001`, `axp202`, `ws2812`, `i2c_buspool`; from IDF: NimBLE, esp_hid; component manager: `espressif/esp_tinyusb` ^3.0.1 |
| sdkconfig | TinyUSB HID count 1, NimBLE on; **CDC and DFU are disabled for now in FW v1.1.6 and are on the update roadmap.** |

```powershell
cd "MCU Software/Orbi"
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

Console output goes to UART0. USB-C is wired to the S3 native USB: once TinyUSB is installed it is the HID device, and for now (FW v1.1.6) the console is only visible on the UART1 header of a bare board.

**Partition table** (`partitions.csv`, application images in 8 MB flash):

| Partition | Offset | Length | Purpose |
|-----------|--------|--------|---------|
| nvs | 0x9000 | 0x6000 | configuration, BLE bonds |
| otadata | 0xf000 | 0x2000 | OTA boot pointer |
| phy_init | 0x11000 | 0x1000 | RF calibration |
| ota_0 | 0x20000 | 0x180000 | application (serial flashing writes here) |
| ota_1 | 0x1a0000 | 0x180000 | second application slot |

---

## 2. Directory layout

```
MCU Software/Orbi/
├── main/
│   ├── main.cpp              app_main, test routines (ORBI_TEST)
│   ├── syscore/
│   │   ├── sys.cpp/.h        Sys singleton: state machine, five business loops, transport switching
│   │   ├── tasks.cpp/.h      task creation, stack and priority constants
│   │   └── pwr.cpp/.h        AXP202 wrapper: interrupt, battery, events
│   ├── joystick/
│   │   ├── joystick.cpp/.h   sampling and calibration flow
│   │   └── motion.cpp/.h     magnetic forward model and L-M solver
│   ├── link/
│   │   ├── hid.cpp/.h        shared layer: report buffer, axis scaling, routing
│   │   ├── ble_hid.cpp/.h    BLE transport, bonds, pairing window, connection parameters
│   │   ├── usb_hid.cpp/.h    USB descriptors and TinyUSB transport
│   │   └── esp_hid_gap.c/.h  BLE GAP glue (adapted from an IDF example)
│   ├── cfg/
│   │   ├── config.cpp/.h     UserConfig definition and NVS storage
│   │   ├── cfg_rw.cpp/.h     configuration protocol core (transport-agnostic)
│   │   ├── cfg_ble.cpp/.h    BLE GATT configuration service
│   │   └── cfg_usb.cpp/.h    USB feature report configuration channel
│   └── gpio/
│       ├── key.cpp/.h        key debounce and gestures
│       └── led.cpp/.h        WS2812 effect engine
├── components/
│   ├── tmag3001/             TMAG3001 I²C driver
│   ├── axp202/               AXP202 register driver
│   ├── ws2812/               RMT WS2812 driver
│   └── i2c_buspool/          I²C bus sharing and device registry
├── partitions.csv
└── sdkconfig
```

---

## 3. Startup and state machine

```
app_main
  └─ Sys::start()
       1. load configuration (NVS → UserConfig)
       2. initialise lighting, power (AXP202), keys, joystick sensors
       3. self test → enter Calibrating, the joystick task starts calibration
       4. start HID: BLE by default, or USB according to configuration
       5. tasks::start(): create the KEY / JOY / HID / LED / SYS tasks
```

States are defined in `Sys::State`:

| State | Meaning | Status effect |
|-------|---------|---------------|
| Boot | Power-up, boot animation plays | Boot event (rainbow sweep) |
| SelfTest | Peripheral self test | Idle breathing |
| Calibrating | Calibration in progress, knob must rest | Blue blink |
| Idle | No host, waiting | Very dim breathing |
| Pairing | Pairing window open | Pairing effect |
| Running | Host ready (BLE encrypted or USB mounted) | User effect (ready) |
| Fault | Fault | Red fast blink |

- `Running` is entered when `BleHid::isEncrypted() || UsbHid::isMounted()`; when neither holds the state returns to `Idle`.
- The pairing window only makes sense on BLE. While USB is mounted, the `OpenPairing` command returns `BadState`.

---

## 4. Task model

| Task | Entry | Core | Priority | Stack (bytes) | Responsibility |
|------|-------|------|----------|---------------|----------------|
| KEY | `Sys::keyLoop` | 0 | 2 | 3072 | key events, key combinations (pairing window / download mode) |
| JOY | `Sys::joyLoop` | 0 | 4 | 6144 | sample every 4 ms, drive `Joystick::update()`, produce a pose |
| LED | `Sys::ledLoop` | 0 | 1 | 3072 | refresh the WS2812 frame |
| HID | `Sys::hidLoop` | 1 | 2 | 3072 | take the latest pose, send reports, handle battery values and transport switching |
| SYS | `Sys::sysLoop` | 1 | 3 | 4096 | main state machine, message dispatch, power polling, `CfgBle::update()` |
| pwr_irq | `PWR::_irqTask` | any | 3 | 1536 | wait for the AXP202 interrupt and turn it into events |
| nimble_host | `nimble_port_run` | 0 | max−4 | 4096 | BLE protocol stack, all GATT callbacks |
| tinyusb_device | esp_tinyusb | 1 | 5 | 4096 | USB protocol stack, `tud_*` callbacks |

- Tasks communicate through FreeRTOS queues (messages, pose, battery) and task notifications (key bits, switch bits); no mutexes are used for now (FW v1.1.6).
- `hidLoop` period: 4 ms when USB is mounted; connection interval + 1 ms when BLE is connected; 100 ms when nothing is connected.
- `CfgRW` is touched by the SYS task, `nimble_host` and `tinyusb_device`; it is currently unlocked (see section 11).

---

## 5. Sampling, calibration and solver

### 5.1 Sampling

`Joystick` owns the three TMAG3001 sensors, split across two I²C buses. Every 4 ms (250 Hz) it reads 3 sensors × 3 axes = 9 field components in mT.

### 5.2 Magnetic model

`Motion` describes the knob with a six-dimensional pose `(x, y, z, rx, ry, rz)`:

- The knob rotates about the pivot (0, 0, 21.85) mm and translates as a whole.
- At rest each magnet sits 5.85 mm directly above its own sensor and moves rigidly with the knob.
- Each magnet is a cylinder of radius 3 mm and length 6 mm; the magnetic charge sheets on its end faces are integrated over the area with 6 radial and 16 angular steps. Every element contributes its vector to the sensor.
- The contributions of the three magnets add linearly to give nine predicted values; each magnet's remanence `br` and polarity are handled separately.

Notes are in [Orbi Algorithm](Orbi%20Algorithm).

### 5.3 Calibration

`Joystick::calibrate()` is a blocking flow. During it `hidLoop` still sends reports but the state is Calibrating:

1. Collect resting readings and require the peak-to-peak field to stay below a threshold.
2. For each sensor, derive the magnet remanence `br` from the resting `bz` (assuming the magnet faces the sensor squarely); the top-face charge model means `br` reflects the real magnetisation.
3. Solve the resting zero: `Motion::update()` keeps solving, and when the pose changes stay below a threshold over several frames the stick counts as still and the pose is recorded as zero. Timeout is 10 seconds; 10 consecutive quiet samples are needed.
4. The result (`calib_valid`, `calib_br[3]`, `calib_pose_zero[6]`) is written to configuration and reported to the PC.

If the knob is tilted while calibrating, `bz` is smaller, `br` is underestimated and the residual stays high afterwards. Always calibrate with the stick resting naturally at zero.

### 5.4 L-M solver

`Motion::update()` runs once per frame:

```
input:  9 measured field components b_meas
start:  previous pose
loop (at most 9 iterations, until the residual change drops below DEADZONE = 1.0):
  1. evaluate the forward model at the current pose, get the residual 6-vector
  2. finite-difference Jacobian 9×6 (0.01 mm translation step, 0.001 rad rotation step)
  3. form JᵀJ + λI with right-hand side −Jᵀr
  4. Cholesky solve the 6×6 system for the increment delta
  5. try the update: if the residual drops accept it and λ /= 3, otherwise λ × 3 and retry
       λ ranges from 0.0005 to 30
output: pose increment, accumulated into _joystick_pose
```

- **Residual** is a normalised norm of measurement minus prediction: about 0.3–0.4 at rest, 1–3 while moving, above 10 when the model no longer matches (loose magnet, bad calibration).
- **Slowdown guard:** when the residual is below 0.8 (the reading is already explained well) the solver may only advance once every 160 ms and at most 0.025 mm / rad per step, so noise does not make the output shake at rest.
- **Zero** is recorded at `begin()` / `calibrate()`; `update()` outputs the pose relative to zero. After calibration there is also automatic zero capture: while the stick rests, `Motion::update()` records the zero again by itself, giving up after 10 seconds if the stick does not settle.

### 5.5 Normalisation

`HID::setPose()` applies, per axis:

```
|v| < deadzone            → 0
otherwise out = 350 × (|v| − deadzone) / (full_scale − deadzone), clamped to ±350
negate according to invert_mask
```

Defaults: deadzone 0.060 mm translation, 0.0075 rad rotation; full scale 1.5 mm and 0.14 rad; invert mask `0x36`. All of these live in `UserConfig` and can be changed by the PC.

---

## 6. HID reports

`HID` is the report layer shared by both transports; it only holds `pose[6]` and `buttons`.

**Report descriptor** (`link/hid.h`, `hid_report::MAP`, shared by BLE and USB):

| Report | ID | Content |
|--------|----|---------|
| Input | 1 | 6× int16 (X, Y, Z, Rx, Ry, Rz) + 8 button bits |
| Feature | 2 | 63 bytes, vendor-defined usage page 0xFF00, used for USB configuration |

The input report is 13 bytes; the host buffer is 14 bytes including the ID. Before sending, `HID::sendReport()` packs the six axes little-endian, appends the button byte and then clears the buttons — button events are one-shot.

Button bits:

| Bit | Event |
|-----|-------|
| 0 / 1 / 2 | KEY1 single / double / long press |
| 3 / 4 / 5 | KEY2 single / double / long press |
| 6 / 7 | reserved |

Logical range ±350, rest value 0. Generic Desktop 0x01, Multi-axis Controller 0x08; Blender and friends recognise it directly.

**Pacing:** `hidLoop` uses `vTaskDelayUntil` with a fixed period. USB uses `JOY_PERIOD_MS` (4 ms, 250 Hz); BLE uses connection interval + 1 ms; idle is 100 ms. Only one transport sends at a time: `_trans_type` decides the route.

---

## 7. Transports

### 7.1 BLE (`BleHid`)

- NimBLE + esp_hid as a BLE HID device. The name comes from `hid_device_name` (up to 16 bytes, no terminator), default "Orbi SpaceMouse".
- Advertising and pairing: Just Works (no IO capability), LE Secure Connections on, bonding on. After the first connection the host is bonded; later connections must be encrypted and only then counts as a usable host.
- Serial number `ORBI` + 12 hex digits of the Bluetooth MAC, written into the DIS service together with hardware revision `HW_REVISION` (via `ble_svc_dis_hardware_revision_set`). Battery level uses the BAS service; `setBattery()` only applies on BLE.
- After connecting the firmware asks for a faster connection: 7.5 ms first, then 11.25 ms after 3 seconds if the host refuses, otherwise it accepts whatever interval the host grants. Supervision timeout 400 (4 s).
- Pairing window: `beginPairing()` records the hosts bonded at that moment as a block list and refuses them during the window so an old host cannot steal it; when a new host finishes encryption inside the window, all other bonds are deleted. `clearAllBonds()` removes every bond and stops advertising until a pairing window is opened again.
- Unencrypted link timeout: `link_encrypt_timeout_ms` (default 5000), the link is dropped afterwards.
- **Only one host is remembered:** only the newest bond survives pairing.
- `BleHid::end()` parks the stack: stops advertising, disconnects and refuses new connections; memory is not released because IDF's `esp_hidd_dev_deinit()` and `esp_nimble_deinit()` each call `ble_gatts_stop()`, and the second call crashes. If already initialised, `begin()` only clears the parked flag and restarts advertising.

### 7.2 USB (`UsbHid`)

- esp_tinyusb (TinyUSB). The device, configuration, interface, HID, endpoint descriptors and the string table are written in `link/usb_hid.h` as packed structs with default member initialisers, handed to TinyUSB as a byte stream by offset.

| Descriptor | Content |
|------------|---------|
| Device | bLength 18, bcdUSB 2.00, class 0, bMaxPacketSize0 64, VID 0x1209, PID 0x3D01, bcdDevice = firmware version, iManufacturer 1 / iProduct 2 / iSerial 3 |
| Configuration | wTotalLength 34, one interface, self powered (0xC0), 150 mA (0x4B×2) |
| Interface | class 3 (HID), subclass 0, protocol 0, one endpoint |
| HID | bcdHID 1.11, one subordinate descriptor: type 0x22, length `hid_report::REPORT_MAP_SIZE` (67) |
| Endpoint | 0x81 IN, interrupt, 16 bytes, bInterval 1 ms |
| Strings | 0: English 0x0409; 1: manufacturer; 2: product; 3: `ORBI` + MAC |

- `CFG_TUD_HID_EP_BUFSIZE` defaults to 64 bytes including the report ID, so the feature report payload is 63 bytes and Windows reports `FeatureReportByteLength = 64`.
- Attach and detach arrive through `cfg.event_cb` as `TINYUSB_EVENT_ATTACHED / DETACHED`; `tud_hid_report(1, ...)` is only allowed while `_mounted`.
- Data goes through `tud_hid_report(1, buf, 13)`; configuration goes through `tud_hid_get_report_cb` / `tud_hid_set_report_cb` (section 9.4).
- Before entering download mode, `Sys::enterUsbDownload()` uninstalls TinyUSB, calls `usb_new_phy(USB_PHY_CTRL_SERIAL_JTAG, USB_PHY_TARGET_INT)` to hand the shared PHY back to USB-Serial-JTAG, sets `RTC_CNTL_FORCE_DOWNLOAD_BOOT` and resets. Without that hand-back the ROM download mode shows up in Windows as an unrecognised USB device.

### 7.3 Switching policy

```
boot: initial transport from hid_transport (USB when ==2, otherwise BLE)
USB plugged (AXP202 VBUS event):
    _hid.begin(Usb)            install TinyUSB, route reports to USB
    BleHid::end()              disconnect BLE, stop advertising, park
USB unplugged:
    _hid.end(Usb)              uninstall TinyUSB, route back to BLE
    _hid.begin(Ble)            resume advertising
```

Switching happens in `hidLoop`, triggered by task notifications that `Sys::sysLoop()` sends on power events.

---

## 8. Configuration storage (NVS)

`UserConfig` is exactly 108 bytes; field order is storage order, and any change must bump `Config::CFG_VERSION` (currently 7).

| Group | Field | Default | Notes |
|-------|-------|---------|-------|
| Joystick | `joystick_deadzone_mm` / `_rad` | 0.060 / 0.0075 | per-axis deadzone |
| | `joystick_full_scale_mm` / `_rad` | 1.5 / 0.14 | full scale |
| | `joystick_invert_mask` | 0x36 | bits 0–2 translation, bits 3–5 rotation |
| Lighting | `led_enabled` / `led_brightness` | true / 30 | switch, percent brightness |
| | `led_gamma` | 1.70 | sRGB-like response |
| | `led_wb[3]` | 227, 255, 145 | per-channel gain |
| | `led_color_plain` | 0x22ECDB | colour of single-colour effects |
| | `led_joystick_effect` | 0 | 0–6, seven user effects |
| | `led_key_enabled` / `led_key_mask` / `led_key_flash_ms` / `led_color_key` | true / 3 / 500 / 0xFFFFFF | key flash |
| | `led_builtin_led` | false | on-board status LED |
| Link | `hid_transport` | 0 | 0 auto, 1 BLE only, 2 USB only (boot selection only) |
| | `hid_device_name[16]` | "Orbi SpaceMouse" | BLE advertised name, no terminator |
| Behaviour | `pairing_window_s` | 60 | pairing window in seconds |
| | `link_encrypt_timeout_ms` | 5000 | unencrypted link timeout |
| Battery | `pwr_charge_ma` | 1400 | 300–1800 in 100 mA steps |
| Calibration | `calib_valid` / `calib_br[3]` / `calib_pose_zero[6]` | — | calibration result, read-only for the PC |

Storage: NVS namespace `orbi`, key `user_cfg`. `Config::load()` checks magic `ORBI` and the version and falls back to defaults on mismatch; `save()` writes the whole block. `reset()` fills magic, version, reserved and defaults together.

---

## 9. Configuration protocol (`CfgRW`)

The protocol core is transport-agnostic: `CfgRW` packs, validates, executes commands and refreshes status; `CfgBle` and `CfgUsb` only move bytes.

### 9.1 Configuration blob (120 bytes)

| Offset | Length | Content |
|--------|--------|---------|
| 0 | 4 | magic `0x4942524F` (`'ORBI'` on the wire) |
| 4 | 2 | protocol version `CFG_VERSION − 6` (currently 1) |
| 6 | 2 | payload length 108 |
| 8 | 2 | reserved |
| 10 | 108 | `UserConfig` |
| 118 | 2 | CRC-16/CCITT-FALSE over the first 118 bytes |

- `readBlobChunk(offset, out, max)`: rebuilds the snapshot from the live configuration and recomputes the CRC first, then copies the requested slice.
- `writeChunk(offset, data, len, complete)`: the offset must equal the number of bytes received so far; overflow or out-of-order resets the buffer; when the 120th byte lands, `_applyBlob()` validates and applies.
- `_applyBlob()` checks magic, version, length and CRC in that order; on success it copies into `UserConfig`, saves NVS and calls `Sys::applyUserConfig()`. Any failure only logs and returns false.

### 9.2 Commands

| Code | Command | Arguments | Effect |
|------|---------|-----------|--------|
| 0x01 | GetConfig | — | returns `Ok`, then the transport sends the blob (BLE notify / USB host reads in chunks) |
| 0x02 | ResetDefault | — | restore defaults, save, apply |
| 0x03 | Save | — | store the current in-memory configuration in NVS |
| 0x04 | Recalibrate | — | knob must rest; returns Busy when busy |
| 0x05 | OpenPairing | u16 seconds (0 = 60) | open the BLE pairing window; returns BadState while USB is mounted |
| 0x06 | ClearBonds | — | delete every bond; returns BadState while USB is mounted |
| 0x07 | Reboot | — | answer first, wait 100 ms, then restart |
| 0x08 | EnterDownload | — | answer first, wait 100 ms, then enter ROM USB download mode |

Result codes: `0x00` Ok, `0x01` UnknownCmd, `0x02` BadLength, `0x03` BadCrc, `0x04` BadVersion, `0x05` Busy, `0x06` NotEncrypted, `0x07` BadState.

`runPending()` handles 0x07 / 0x08: the command only records the pending action; the transport answers first and then calls it, so the acknowledgement is not lost.

### 9.3 BLE channel (`CfgBle`)

Service UUID `4F524249-4346-4701-8000-000000000001`; the characteristics share the prefix with last byte 02–06:

| Characteristic | Last byte | Properties | Content |
|----------------|-----------|------------|---------|
| CFG | 02 | read + notify (read needs encryption) | 120-byte blob; a plain read returns the first slice only, use GetConfig for the whole thing |
| CFG_WRITE | 03 | write (encrypted) | chunks: `[offset u16][data]` |
| CMD | 04 | write (encrypted) | one command byte, or command + arguments |
| CMD_RESP | 05 | read + notify | 2 bytes `{command, result}`; a read returns the last result |
| STATUS | 06 | read + notify | 32-byte status snapshot |

- Chunk size follows the connection MTU: `chunk = MTU − 3 − 2`, MTU default 247.
- When CFG_WRITE has collected 120 bytes, the device notifies `[0x03, result]` on CMD_RESP: the first byte is the fixed `Save` code 0x03, the second is 0 for success and 3 for failure (`BadCrc` in fact covers every validation failure).
- The explicit 0x03 Save command answers `[0x03, 0x00]`.
- `CfgBle::update()` is called once a second by the SYS task; it refreshes the snapshot and notifies STATUS when there is a subscriber; without a subscriber it only updates.

### 9.4 USB channel (`CfgUsb`)

Feature Report ID 2, request and reply are both 63 data bytes (Windows sees 64 including the ID). Host writes a request with `SET_REPORT` and immediately reads the reply with `GET_REPORT`; the device keeps the reply in `_host_reply[63]`.

Requests:

| First byte | Request | Format |
|------------|---------|--------|
| 0x01 | ReadConfig | `[0x01][offset u16]` |
| 0x02 | WriteConfig | `[0x02][offset u16][data ≤60]` |
| 0x03 | Command | `[0x03][command][args…]` (codes as in 9.2) |
| 0x04 | ReadStatus | `[0x04]` |

Replies:

| First byte | Reply | Content |
|------------|-------|---------|
| 0x81 | Config data | `[0x81][offset u16][data ≤60]` |
| 0x82 | Operation result | `[0x82][request code or command][0 ok / 1 fail]` |
| 0x83 | Status | `[0x83][32-byte status]` |
| 0x8F | Error | `[0x8F][reason: 1 empty packet, 2 too short, 3 unknown request]` |

- Writing the configuration takes two packets, at offsets 0 and 60, 60 bytes each. Success on the first packet only means "buffered"; only the second packet returning 0 means the CRC passed and the configuration is applied and saved.
- Write failures always return result 1 (no finer reason; details are in the device log). Read, write, command and status all share the same feature report.
- `CfgUsb::send()` copies the reply and then calls `runPending()`, so reboot-type commands act here.

### 9.5 Status snapshot (32 bytes)

| Offset | Length | Content |
|--------|--------|---------|
| 0–2 | 3 | firmware version major / minor / patch |
| 3 | 1 | `Sys::State` enum value |
| 4 | 1 | status LED effect |
| 5 | 1 | user joystick lighting effect |
| 6 | 1 | flags |
| 7 | 1 | pairing window seconds left |
| 8–9 | 2 | uptime in minutes |
| 10–13 | 4 | solver residual float |
| 14 | 1 | BLE connection interval ms, 0 when not connected |
| 15 | 1 | current report period ms |
| 16–17 | 2 | charge current mA |
| 18–19 | 2 | discharge current mA |
| 20–21 | 2 | battery voltage mV |
| 22 | 1 | battery percent 0–100 |
| 23–31 | 9 | hardware revision ASCII, e.g. `Rev1.1`, zero padded |

Flags: bit0 USB plugged; bit1 charging; bit2 BLE encrypted; bit3 calibration valid; bit4 pairing window open; bit5 BLE subscribed; bit6 fully charged; bit7 USB mounted.

`refreshStatus()` is throttled to once a second: both BLE push and USB polling see at most one refresh per second.

---

## 10. Lighting, keys, power

### 10.1 Lighting engine

- Output: IO45 → 10× WS2812B, RMT driven, 24 bits GRB per LED.
- Seven user effects: plain single colour, single-colour breathing, single-colour breathing wave, static rainbow, spinning rainbow, single colour following tilt, rainbow following tilt.
- System status effects: Off, Idle (very dim breathing), Pairing, ReadyUsrEffect (ready, user effect shown), Calibrating (blue blink), LowBattery (amber pulse), Charging (green breathing), Error (red fast blink).
- Short events: Boot (rainbow sweep), PairDone, PairFail; they take priority over the background effect.
- Key flashes and tilt follow; `led_gamma`, `led_brightness`, `led_wb`, `led_color_*` are configurable.
- The charging indication only appears while really charging, so an idle charger is not reported as charging.

### 10.2 Keys

- The `Key` class: 15 ms debounce, 350 ms double-click interval, 700 ms long press. Each key reports single, double and long press.
- Events are delivered to `hidLoop` as task notification bits and packed into the button byte of the report.
- Combination: both keys held for 4 seconds open the pairing window, 8 seconds enter download mode.

### 10.3 Power management

- `PWR` wraps the AXP202: interrupt pin IO8; `_irqTask` waits for interrupts and latches `usb_plugged / usb_unplugged / low_battery` events.
- `begin()` configures: charge target 4.20 V, charge current `pwr_charge_ma` (default 1400 mA), VBUS current limit unlimited, Vhold 4.7 V, Voff 2.8 V.
- `update()` reads voltage, charge and discharge current, battery percent, charging and full status; SYS polls once a second and passes changes to HID through a queue to update the BLE battery level.
- The status LED follows battery level and charging state (low battery, charging, back to the user effect once full).

---

## 11. Debugging, known limits and recovery

### Debug switch

`main/cfg/config.h`:

```c
#define ORBI_DEBUGGING 0   // 0 = normal firmware, 1 = test (with ORBI_TEST in main.cpp)
```

- At 0: the log macros of SYS, LED, JOY, BLE, USB and CFG (BLE/RW/USB) expand to nothing, so runtime logs disappear at compile time; the test routines in `main.cpp` are not compiled; the statistics counters in `sys.h` take no space.
- At 1: those logs and tests are enabled. `ORBI_TEST` values 1–5 run key, lighting, power, gamma and combined tests respectively.
- `link/esp_hid_gap.c` is IDF example code; its logs are not wrapped.

### Known limits

| Item | Notes |
|------|-------|
| Config channel concurrency | `CfgRW` is touched by SYS, `nimble_host` and `tinyusb_device` without a lock; `_blob` / `_status` could theoretically be read mid-rebuild |
| BLE remembers one host | a new host finishing pairing deletes the other bonds |
| BLE report descriptor | shared with USB, so BLE also declares Feature report 2 (not handled over BLE) |
| Windows HID collections | one device may appear as two collections (`HID-compliant device` and `Orbi SpaceMouse`); only the one with the product name delivers data |
| Calibration prerequisite | the knob must rest at zero; otherwise `br` is mis-derived and the residual stays high |
| `hid_transport` | only selects the initial transport at boot; after that VBUS events switch automatically and the setting is not read |
| BLE `end()` | parks the stack instead of releasing it (a double `ble_gatts_stop()` crashes) |

### Recovery

- **USB download mode:** hold both keys for 8 seconds, or use the download-mode command from the PC app (0x08). The firmware uninstalls TinyUSB, hands the PHY back to USB-Serial-JTAG, sets the force-download bit and resets; once the ROM USB serial port appears on the host, flash with `idf.py -p COMx flash`.
- In download mode the ROM USB serial and TinyUSB share the same physical port; only one can be active at a time.
- **FW v1.1.6 note:** after power-up the host may play a "device disconnected" sound; that is the USB-Serial-JTAG serial port disappearing when TinyUSB takes over the PHY. USB HID itself works normally.
- **Bare-board recovery:** the BOOT / RST keys on the main board enter download mode directly; the UART1 header (TX/RX/GND/3V3) gives console access.

---

## Other documents

- [Project overview](../README.md)
- [Hardware documentation](../Hardware/README.md)
- [Orbi Algorithm notes](Orbi%20Algorithm)
