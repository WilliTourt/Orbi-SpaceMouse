#

<div align="center">
  <img src="Imgs/Arts/Orbi%20SpaceMouse.png" alt="Title" width="65%">
</div>

> [ENGLISH](README.md) | [中文](README-zh-CN.md)

### Orbi —— Put every dimension in orbit. 

**Orbi is a six-degree-of-freedom input device for CAD and 3D viewports.**

**Watch the video: [Bilibili](https://www.bilibili.com/video/BV1WnSczHEm3)**，or view the [40 secs demo](/demo.mp4)

**Buy products or parts packages: [Bilibili product link](https://mall.bilibili.com/neul-next/detailuniversal/detail.html?page=detailuniversal_detail&itemsId=43149082&loadingShow=1&noTitleBar=1&msource=merchant_share#noReffer=true)**, if you cannot access to bilibili but still want a product, please email me willitourt@foxmail.com

**DIY Cost:** ~130 CNY (~18.5$) if you have JLCPCB coupons, otherwise ~220(~31.5$).

Under the knob hide three small magnets, and on the main board sit three TMAG3001 magnetic sensors. Push, twist, tilt or lift the knob and the magnetic field changes. The ESP32-S3 solves the pose in real time with the LM algorithm and reports it as a standard HID multi-axis controller. Plug in USB-C and it is a wired device; unplug it and BLE takes over.

The Windows companion software, Orbi Studio, handles axis tuning, lighting control, per-application profiles and docking with the host software you actually model in.

The exterior is inspired by 3DConnexion SpaceMouse Wireless.

| <img src="Imgs/Album/IMG_20261218_170735.png" alt="Orbi" style="width: 65%; height: auto;"> | <img src="Imgs/Album/IMG_20261218_171118.png" alt="Orbi" style="width: 65%; height: auto;"> |
|-|-|

## Features

- **True six degrees of freedom:** one knob gives three translation axes and three rotation axes, measured contactlessly through magnetic fields
- **Dual-mode connection:** USB HID (full speed, 250 Hz) and Bluetooth LE HID (~125 Hz). Switching is automatic, and a preferred transport can be configured.
- **Standard multi-axis HID:** Generic Desktop / Multi-axis Controller, so any 3D software that knows space mice can read it without a driver. Software adapted through Orbi Studio feels even smoother.
- **Very high precision:** the L-M algorithm iterates numerically on data from three magnetic sensors to solve the six-axis pose. The pose residual sits right at the sensor's background noise floor.
- **Two user-configurable keys:** each key distinguishes single click, double click and long press, and can be assigned shortcuts, macros and more.
- **RGB lighting:** ten WS2812B LEDs with several user effects, plus system indications for boot, calibration, pairing, charging, low battery and fault.
- **Battery powered:** a single 2200 mAh Li-ion cell with an AXP202 PMIC; charging and USB state are mirrored on the status LED.
- **Orbi Studio configuration software:** per-axis deadzone, response curve, inversion and output range; mouse emulation, shortcut and macro mapping; per-application profiles; host software integration. **Windows only for now.**

## Hardware

<img src="Imgs/Scr/Orbi XRay.png" alt="Orbi" style="width: 65%; height: auto;">

<img src="Imgs/Scr/Orbi XRay Top.png" alt="Orbi" style="width: 65%; height: auto;">

| Component | Part | Notes |
|-----------|------|-------|
| **MCU** | ESP32-S3 | Dual-core Xtensa LX7 up to 240 MHz, 8 MB flash, native USB-OTG and Bluetooth LE |
| **Magnetic sensors** | 3× TMAG3001 | 3-axis Hall-effect magnetic sensors, I²C 400 kHz |
| **Power management** | AXP202 | Li-ion charging, fuel gauge, charge and discharge current, battery voltage, USB VBUS detection |
| **Battery** | 2200 mAh single-cell Li-ion | Charged through USB-C |
| **Keys** | 2× tactile buttons | - |
| **Lighting** | 10× WS2812 RGB + 1 status LED | - |
| **Magnets** | 3× NdFeB N52, Ø6×3mm mm | Pressed into the knob, nominal remanence about 1450 mT |
| **Mechanics** | Compliant-mechanism knob | Shell parts and diffuser are 3D printed. An aluminium base weight is added. |
| **Boards** | Main board + bottom board | Designed in EasyEDA Pro; schematics, Gerbers, BOMs and colourised silkscreen files are in the Hardware folder |

For details see: [Hardware documentation](Hardware/README.md), [Assembly guide](Hardware/Assembling%20guide.md)

## Sensing and solver

Data flow:
```
9 magnetic field components (3 sensors × 3 axes) ->
forward model: knob pose (x, y, z, rx, ry, rz) predicts the field at each sensor ->
Levenberg–Marquardt, Jacobian (finite differences), damped normal equations, Cholesky solve ->
pose update, λ adapted with the residual until convergence ->
int16 HID values (−350 … +350)
```

From the simplest derivation for a single coaxial magnet, through the 3D magnetic field model, to the final LM solver, see the original notes: [Orbi Algorithm](MCU%20Software/Orbi%20Algorithm).

## Firmware

Architecture:

```
MCU Software/Orbi/
├── main/
│   ├── main.cpp            entry point
│   ├── syscore/            state machine, RTOS task loops, power management
│   ├── joystick/           TMAG3001 sampling and the LM solver
│   ├── link/               HID report layer, BLE transport, USB transport, BLE GAP
│   ├── cfg/                user configuration storage, configuration protocol, BLE and USB backends
│   └── gpio/               keys and LED effects
├── components/
│   ├── tmag3001/           magnetic sensor driver
│   ├── axp202/             power management driver
│   ├── ws2812/             LED strip driver
│   └── i2c_buspool/        I²C bus sharing
├── partitions.csv          NVS, OTA data, PHY and two OTA application slots
└── sdkconfig
```

- **ESP-IDF v6.1**, target `esp32s3`, C++ with `-Wall -Wextra -Werror`; ESP TinyUSB comes from the component manager, NimBLE and esp_hid from IDF.
- **Five main business tasks plus two or three connection tasks**, bound to the two cores: KEY, JOY, LED, SYS, HID. The BLE host runs on core 0 as `nimble_host`, TinyUSB on core 1.
- **Report format:** report ID 1, 13 bytes: six signed 16-bit little-endian values (±350) followed by one byte of button events (bits 0–2 are KEY1 single/double/long, bits 3–5 are KEY2).
- **Report pacing:** 4 ms (250 Hz) when USB is mounted, connection interval + 1 ms over BLE, 100 ms when nothing is connected.
- **Identifiers:** VID `0x1209`, PID `0x3D01`, product name "Orbi SpaceMouse", serial number `ORBI` + 12 hex digits of the Bluetooth MAC, bcdDevice follows the firmware version.
- **Version:** `ORBI_VERSION`, `FW_MAJOR/MINOR/PATCH` and `HW_REVISION` all live in `main/cfg/config.h`.

For detailed build and flashing instructions and the main software description, see: [Software documentation](MCU%20Software/README.md)

---

## Orbi Studio

Orbi Studio is the Windows companion software, written in C++ with Qt 6 Widgets and OpenGL.

| Home | Device configuration |
| --- | --- |
| <img src="Imgs/Scr/Screenshot 2026-12-20 000041.png" alt="Orbi Studio" style="width: 100%; height: auto;"> | <img src="Imgs/Scr/Screenshot 2026-12-20 000411.png" alt="Orbi Studio" style="width: 100%; height: auto;"> |
| Settings | Axis configuration |
| <img src="Imgs/Scr/Screenshot 2026-12-20 000506.png" alt="Orbi Studio" style="width: 100%; height: auto;"> | <img src="Imgs/Scr/Screenshot 2026-12-20 000642.png" alt="Orbi Studio" style="width: 100%; height: auto;"> |
| Lighting | Key configuration |
| <img src="Imgs/Scr/Screenshot 2026-12-20 000751.png" alt="Orbi Studio" style="width: 100%; height: auto;"> | <img src="Imgs/Scr/Screenshot 2026-12-20 000814.png" alt="Orbi Studio" style="width: 100%; height: auto;"> |

- **Device configuration:** read and write the configuration over BLE or USB; shows firmware version, hardware revision, serial number, plus real-time battery, the two currents, solver residual, connection interval, report rate, key events, lighting state and magnetic calibration values, and more.
- **Axis tuning:** per-axis deadzone, response sensitivity, direction, output range.
- **Mapping:** turns processed axes and key events into mouse movement, wheel, keystrokes, drags and time-ordered macros.
- **Per-application profiles:** rules matched on foreground process name and window title; entering an application applies its profile.
- **Desktop integration** · [Supported software in Orbi Studio v1.7.1](SUPPORTED_SOFTWARE.md)
  - **Blender:** the "Orbi 3D Mouse" add-on receives the six processed axes through shared memory.
  - **LCEDA Pro:** an extension connects to OrbiStudio over a local WebSocket bridge and pans, zooms and rotates the schematic, PCB and 3D preview.
  - **SolidWorks:** a dedicated COM add-in.
  - **navlib:** a shim that exposes Orbi as a 3Dconnexion navlib device to applications speaking that interface (such as **KiCad**).
  - Other keyboard and mouse emulation, such as **Bambu Studio**.

### Building

Requirements: Windows, Qt 6 (Widgets, OpenGL, OpenGLWidgets, Concurrent, Network), MSVC 2022 with CMake and Ninja.

```bat
cd "PC Software"
build.cmd
```

The result is `build\Orbi Studio.exe`. `installer\`, `release.cmd` and `register-tdx.cmd` are helper scripts for packaging and navlib registration.

## Usage

1. **Charge and power up:** connect USB-C. The LEDs run the boot animation, the status LED follows the state, and every start also calibrates the magnetic field of the magnets.
2. **Calibration:** the device asks for the knob to rest; it captures the magnet strength and the zero pose automatically. A residual around 0.2–0.4 means an excellent fit.
3. **Over USB:** plug in the cable and Windows enumerates the HID device directly; turning the knob gives a 250 Hz stream of six-axis reports. **Note for FW v1.1.6: after power-up there is one "device disconnected" sound; that is actually the ESP32 Serial-JTAG disconnecting. The USB HID connection is working normally.**
4. **Over Bluetooth:** unplug the cable. The device advertises as "Orbi SpaceMouse"; pair it from the system Bluetooth settings. The pairing window stays open for the duration set in the configuration. For now only one host is remembered. Open the pairing window through Orbi Studio or by holding both keys for 4 seconds.
5. **Tune in Orbi Studio:** adjust deadzone, curve, direction and output scale; changes are written back to the device and saved to NVS.
6. **Pairing and recovery:** hold both keys for 4 seconds to open the pairing window, 8 seconds to reboot into the ROM's USB firmware download mode.

### Status indicators

- **The 10 rim LEDs** show the current state effect: boot, calibration, pairing, ready (user effect), charging, low battery or error. (Docs TODO: list an effect table.)
- **The Orbi Studio interface** lists state, lighting effect, battery, currents, residual, connection interval and the six-axis readout.

## Repository layout

```
Orbi-SpaceMouse/
├── Hardware/
│   ├── PCB/            EasyEDA Pro project, Gerbers, DXF, netlists, silkscreen assets
│   ├── BOMs/           main board and bottom board BOMs
│   └── 3D/             STEP and 3MF models, SolidWorks parts
├── MCU Software/
│   ├── Orbi/           ESP-IDF firmware
│   └── Orbi Algorithm/ magnetic model and solver derivation notes
├── PC Software/        Orbi Studio
└── LICENSE             MIT
```

### Other documents

- [Project overview](README.md)
- [Hardware documentation](Hardware/README.md)
- [Orbi Algorithm notes](MCU%20Software/Orbi%20Algorithm)
- [Changelog](CHANGELOG.md)
- [TODOs](TODOs.md)

## Credits

- **Firmware:** Espressif's ESP-IDF, ESP TinyUSB and NimBLE.
- **PC software:** Qt 6; Windows Runtime GATT API; Windows HID class API.
- **USB IDs:** VID `0x1209` comes from [pid.codes](https://pid.codes).
- **Design files:** EasyEDA Pro; SolidWorks.

### Projects referenced

- [sb-ocr / cad-mouse-mk2](https://github.com/sb-ocr/cad-mouse-mk2)
- [spoter368 / os3m-software](https://github.com/spoter368/os3m-software)
- [AndunHH / spacemouse](https://github.com/AndunHH/spacemouse)

---

## License

[MIT](LICENSE)
