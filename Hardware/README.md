# Orbi Hardware

> [ENGLISH](README.md) | [中文](README-zh-CN.md)

The Orbi hardware is split across two boards, a **main board** and a **bottom board**, stacked together through a 12-pin 2.0 mm board-to-board connector. The main board carries the magnetic sensing, the MCU, the lighting and the keys; the bottom board carries the USB-C connector, the Li-ion charger and the power distribution. Both boards are designed in EasyEDA Pro; the mechanical parts are modelled in SolidWorks and exported to STEP.

<img src="PCB/Imgs/MomBoard/Orbi%20MomBoard%20%20PCB%203D%20Top%20%28Colorized%20Silkscreen%29.png" alt="Main board top" style="width: 65%; height: auto;">

<img src="PCB/Imgs/BottomBoard/Orbi%20BottomBoard%20%20PCB%203D%20Top.png" alt="Bottom board top" style="width: 65%; height: auto;">

## Contents

- [Key components](#key-components)
- [Main board: MCU and pinout](#main-board-mcu-and-pinout)
- [Magnetic sensing geometry](#magnetic-sensing-geometry)
- [Bottom board: power and USB](#bottom-board-power-and-usb)
- [Lighting and keys](#lighting-and-keys)
- [Mechanical structure](#mechanical-structure)
- [File listing](#file-listing)
- [Assembly](#assembly)

## Key components

| Designator | Component | Part / spec | Package and notes |
|------------|-----------|-------------|-------------------|
| U4 | MCU module | ESP32-S3-MINI-1-N8 | 2.4 GHz Wi-Fi / BLE, 8 MB flash, on-board antenna |
| U1–U3 | Magnetic sensors | TMAG3001A**2**YBGR (TI) | 3-axis Hall sensors, BGA-6, 1.3×0.8 mm, I²C |
| RGB1–RGB10 | RGB LEDs | WS2812B-MINI-V6 | 4-pin 3.5×3.5 mm, daisy-chained, 3.3 V supply |
| LED | Status LED | 0603 single-colour LED | Connected to IO10 through a 330 Ω resistor |
| KEY1, KEY2 | User keys | TS24CA-H3.8, 160 gf | Side-actuated tactile switches on the main board |
| BOOT, RST | Boot / reset keys | SMD tactile switches | On the main board, wired to ESP_BOOT and ESP_EN |
| UART1 | Debug UART header | HDR-TH 4P, 1.27 mm | TX, RX, GND, 3V3 test points |
| U5 (bottom) | Power management | AXP202 | QFN-48, 6.0×6.0 mm, 0.4 mm pitch |
| USB (bottom) | USB-C receptacle | TYPE-C 16P, L8.00, 3 A | Bottom board; USB 2.0 full-speed signals and power only |
| U1 (bottom) | ESD protection | USBLC6-2SC6 | SOT-23-6, protects D+/D− and VBUS |
| BAT (bottom) | Battery header | WAFER-PH2.0-2PWZ | 2P 2.0 mm right-angle, 3.7 V LiPo |
| NTC (bottom) | Temperature header | ZX-SH1.0-2PWT | 1.0 mm 2P, battery NTC |
| SWC (bottom) | Power switch | HX MST22D18G2 | Wired to the AXP202 PWRON pin |
| BOTTOM_CONN | Board-to-board connector | PM200-2-06-S-4.3 (female) / 5AKE3-6040-206-D0 (male) | 12P, 2.0 mm, vertical SMD |
| R2 (bottom) | Sense resistor | 0.03 Ω 1 % | 1206 |
| L1, L2 (bottom) | Power inductors | 2.2 µH / 4.7 µH | 2.0×1.6 mm |
| — | Battery | 803160 LiPo 3.7 V | 2200 mAh, PH2.0 plug |
| — | Magnets | D6×3 mm NdFeB N52 | The BOM lists six pieces; the model treats each magnet site as a cylinder of radius 3 mm and length 6 mm |

The full lists are in the [main board BOM](BOMs/BOM_Orbi%20V1%20Motherboard_Schematic%20MomBrd._2026-10-09.xlsx) and the [bottom board BOM](BOMs/BOM_Orbi%20V1%20Bottom%20Board_Schematic%20BottomBrd._2026-10-09.xlsx).

---

## Main board: MCU and pinout

<img src="/Imgs/Album/IMG_20261025_210213.jpg" alt="Main board" style="width: 65%; height: auto;">

The pin assignment of the ESP32-S3-MINI-1-N8 module is as follows:

| Function | Pin | Connected to |
|----------|-----|--------------|
| I²C bus A SDA | IO6 | SDA of U1 and U2, pulled up with 2.2 kΩ |
| I²C bus A SCL | IO7 | SCL of U1 and U2, pulled up with 2.2 kΩ |
| I²C bus B SDA | IO13 | SDA of U3, and the AXP202 SDA through the board-to-board connector |
| I²C bus B SCL | IO12 | SCL of U3, and the AXP202 SCL through the board-to-board connector |
| AXP interrupt | IO8 | AXP_IRQ, through the board-to-board connector |
| AXP power enable | IO9 | AXP_PWREN, through the board-to-board connector |
| Strip data | IO45 | 330 Ω series resistor → DIN of RGB1, ten LEDs chained in order |
| Status LED | IO10 | LED0603 through a 330 Ω resistor |
| KEY1 | IO39 | 160 gf tactile switch, 10 kΩ pull-up |
| KEY2 | IO11 | 160 gf tactile switch, 10 kΩ pull-up |
| Native USB | GPIO19 / GPIO20 | D− / D+, through the board-to-board connector to USB-C |
| Debug UART | TX, RX | Brought out to the UART1 1.27 mm header |
| BOOT / RST | GPIO0 / EN | On-board tactile switches with the reset circuit |

- Lighting, keys and two of the magnetic sensors live on the main board; power and USB live on the bottom board. The two I²C buses are routed separately: U1 and U2 share bus A, U3 shares bus B with the AXP202.
- The strip and the status LED run from the 3V3 rail; there is no separate boost converter on the main board.
- The UART1 header is only easy to reach on a bare board. With the enclosure on, USB download mode is entered with both keys held for 8 seconds or with a configuration command.

**SB3: shorts ESP_EN to the AXP202 PWROK pin**; soldering it or leaving it open both work.

---

## Magnetic sensing geometry

Origin at the board axis on the Hall plane, in mm:

| Sensor | Designator | x | y | z |
|--------|------------|---|---|---|
| 1 | U1 | −14.289 | 8.25 | 0 |
| 2 | U2 | 14.289 | 8.25 | 0 |
| 3 | U3 | 0 | −16.5 | 0 |

- The three sensors form a triangle opening upwards.
- The knob pivots at (0, 0, 21.85); the magnet bottoms sit 5.85 mm above the Hall plane.
- At rest each magnet sits directly above its own sensor; the magnets move rigidly with the knob about the pivot. The firmware treats the whole knob as one pose and integrates the field of all three magnets at once: each magnet is a cylinder of radius 3 mm and length 6 mm, integrated over its surface (6 radial steps, 16 angular steps), predicting nine field components at the three sensors.
- The remanence `br` and the polarity of each magnet are derived from the resting reading during calibration; the N52 nominal remanence of about 1450 mT is only a reference upper bound for the initial value.
- The mechanical CAD and DXF files include the sensor positions and PCB outline, see `3D/SolidWorks/DXF/Orbi_MomPCB Hall Sensor Position.DXF` and `Orbi_MomPCB Component Clearance.DXF`.

---

## Bottom board: power and USB

The bottom board is the power entry of the whole device and holds the only external connector.

<img src="/Imgs/Album/IMG_20261220_141045.jpg" alt="Bottom board" style="width: 65%; height: auto;">

**USB-C input**

- The USB-C 16P receptacle only brings out USB 2.0 D+/D− and VBUS; CC1 and CC2 each have a 5.1 kΩ pull-down, so the device asks the host for 5 V as a sink.
- VBUS is protected by the USBLC6-2SC6 ESD array and fed into the AXP202 VBUS pin. D+/D− are protected by the same array and go straight through the board-to-board connector to the native USB pins of the ESP32-S3; there is no USB-to-UART bridge in between.
- So when USB-C is plugged in, what the host sees is the ESP32-S3 USB peripheral: an Orbi HID device when the firmware has TinyUSB installed, or the ROM download / debug serial port when the firmware has handed the PHY back to USB-Serial-JTAG.

**Battery and charging**

- The battery connects through the PH2.0 header to BAT_3V7 and straight into the AXP202 battery pins; battery temperature goes through the NTC header to the AXP202 TEMP_SENSE pin.
- A 0.03 Ω sense resistor together with a 4.7 µH inductor forms the charging path and current measurement with the AXP202.
- Firmware power settings at start-up: charge target 4.20 V, charge current 1400 mA by default (config item `pwr_charge_ma`, 300–1800 mA in 100 mA steps), Vhold 4.7 V, Voff 2.8 V, VBUS current limit set to unlimited.
- The power switch is wired to the AXP202 PWRON pin and turns the device on and off.

**Power rails**

- The AXP202 provides several LDO outputs (LDO1–LDO5, each decoupled) and one DCDC converter: the 2.2 µH inductor L1 produces the 3V3 rail, which feeds the ESP32-S3 module, the three sensors, the LED strip, the keys and the pull-ups on the main board.
- 3V3, GND, the AXP202 I²C lines, IRQ and PWREN all travel through the 12-pin board-to-board connector.

**SB1: short it when no NTC is used.**
**SB2: the single-point connection between AGND and GND.**
**SB3: shorts the AXP202 IPSOUT and PWRON pins**; soldering it is recommended for a stable configuration level.

---

## Lighting and keys

- **Strip:** ten WS2812B-MINI-V6 LEDs chained head to tail, each with four pins (VDD, DOUT, VSS, DIN). Data leaves IO45, passes a 330 Ω resistor into DIN of the first LED, and each DOUT feeds the DIN of the next. Everything runs from 3V3. In firmware it is a ten-pixel strip driven by RMT, eight bits per colour per pixel.
- **Status LED:** a 0603 single-colour LED on the main board connected to IO10 through a 330 Ω resistor, used as the on-board indicator and switchable in configuration.
- **User keys:** KEY1 and KEY2 are TS24CA-H3.8 160 gf side-actuated tactile switches with 10 kΩ pull-ups, active low. Firmware debounces for 15 ms, uses a 350 ms double-click window and a 700 ms long-press threshold, and reports single, double and long press per key. Holding both keys for 4 seconds opens the pairing window; 8 seconds enters download mode.
- **Boot and reset keys:** two extra small tactile switches on the main board wired to ESP_BOOT and ESP_EN for bare-board recovery.

---

## Mechanical structure

The mechanical parts are modelled in SolidWorks; the assembly is [Orbi Assemble.SLDASM](3D/SolidWorks/Orbi%20Assemble.SLDASM) and the exports live in `3D/STEP and 3MF`.

| Part (STEP) | Description |
|-------------|-------------|
| `Orbi_BaseShell.STEP` | Base shell |
| `Orbi_BaseCover.STEP` / `Orbi_BaseCover_For3DPrinting.STEP` | Base cover, plus a version with tolerances adjusted for 3D printing |
| `Orbi_Joystick.STEP` | The knob itself, holding the magnets |
| `Orbi_JoystickSpring_0.8Soft.STEP` / `_1.0Normal` / `_1.2Hard` | Three return springs of different stiffness (0.8 soft / 1.0 standard / 1.2 hard) |
| `Orbi_Diffuser.STEP` | Ring-shaped light diffuser that evens out the ten LEDs |
| `Orbi_BaseButton_Loose.STEP` / `_Tight.STEP` | Base buttons in loose and tight fits |
| `Orbi_PowerSwitch.STEP` | Knob for the power switch |
| `Orbi_BaseAluminumWeight.STEP` | Machined weight that lowers the centre of gravity and improves the feel |

- Shell, knob, diffuser and buttons are 3D printed; for the weight, machined **non-ferromagnetic** parts such as aluminium or brass are recommended.
- The return mechanism is compliant: the knob is recentred by a spring, with no mechanical guide rails. The three spring stiffnesses give three different feels.
- The exterior is inspired by the 3DConnexion SpaceMouse Wireless.
- `3D/SolidWorks/DXF` holds the available main-board layout area, the PCB outlines, the component clearance and the Hall sensor positions — the reference for making the board fit the shell.

---

## File listing

| Path | Contents |
|------|----------|
| `PCB/EasyEDA ProDoc/` | EasyEDA Pro projects: main board v1.0 / v1.1 (common and colour silkscreen) and the bottom board projects |
| `PCB/Gerbers/` | Fabrication files for the main board (colour / common silkscreen) and the bottom board v1.0 / v1.1 |
| `PCB/DXF_MomBoard Colorized Silkscreen v1.1_AutoCAD2007.dxf` | Colour silkscreen DXF of the main board |
| `PCB/Netlist_Schematic_*.tel` | Netlists of the main and bottom board v1.1 |
| `PCB/Imgs/` | Schematic captures and top/bottom renders of both boards |
| `PCB/Orbi PCB Silkscreen Assets/` | Silkscreen artwork (ORBI, SPACEMOUSE, mesh, drag/rotate/scale icons) |
| `BOMs/` | Main board and bottom board BOMs (Excel) |
| `3D/SolidWorks/` | SolidWorks assembly and parts, including reference package models |
| `3D/STEP and 3MF/` | Exports: shell, knob, springs, diffuser, weight, switch, buttons and `Orbi.3mf` |

The online project files (`.epro2`) open with EasyEDA Pro; for fabrication take the latest v1.1 archives under `PCB/Gerbers/`.

---

## Assembly

For the full assembly procedure see the [Assembly guide](/Hardware/Assembling%20guide.md).

- Main board and bottom board mate through the 12-pin 2.0 mm board-to-board connector. The USB-C opening, power switch and battery header are positioned according to the shell.
- The battery is an 803160 3.7 V pouch cell with a PH2.0 plug; watch polarity and the NTC connection when assembling.
- SMD parts are mostly 0402 and 0603. U1–U3 are BGA-6 TMAG3001 sensors, the RGB LEDs are 3.5×3.5 mm WS2812B-MINI-V6, and U5 is a 0.4 mm pitch QFN-48.
- Current revision: Rev1.1; the firmware hardware macro is `HW_REVISION "Rev1.1"` and is reported to Orbi Studio in the status snapshot. The main board has colour and common silkscreen variants; both Gerber sets are present.

---

## Related documents

- [Assembly guide](Assembling%20guide.md)
- [Project overview](../README.md)
- [Firmware and software documentation](../MCU%20Software/README.md)
- [Orbi Algorithm notes](../MCU%20Software/Orbi%20Algorithm)
