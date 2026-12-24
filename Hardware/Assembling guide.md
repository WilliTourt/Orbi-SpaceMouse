# Orbi Assembly Guide

> [ENGLISH](Assembing%20guide.md) | [中文](Assembing%20guide_zh-CN.md)

This guide describes the complete assembly of the Orbi six-degree-of-freedom space mouse. Prepare and check the mechanical, electronic and fastener parts below before starting.

![Assembled Orbi](/Imgs/Album/IMG_20261208_023719.jpg)

---

## 1. Parts

### Mechanical parts

![3D](/Imgs/Guide/3D.jpg)

![Weight](/Imgs/Guide/Weight.jpg)

| Part | Qty | Notes / file |
|------|-----|--------------|
| Knob cover | 1 | `Orbi_Joystick.STEP` |
| Spring assembly | 1 | `Orbi_JoystickSpring_0.8Soft` / `_1.0Normal` / `_1.2Hard`; pick one stiffness to taste, 0.8 recommended |
| Main shell | 1 | `Orbi_BaseShell.STEP` |
| Bottom cover | 1 | `Orbi_BaseCover.STEP`; `Orbi_BaseCover_For3DPrinting.STEP` for 3D printed builds |
| Diffuser | 1 | `Orbi_Diffuser.STEP` |
| Side buttons | 2 | `Orbi_BaseButton_Loose.STEP` or `_Tight.STEP`; choose whichever gives the feel you want after assembly |
| Power switch knob | 1 | `Orbi_PowerSwitch.STEP` |
| Aluminium weight | 1 | `Orbi_BaseAluminumWeight.STEP`; non-ferromagnetic materials such as aluminium or brass are recommended |
| Magnets | 6 pcs (3 double-layer groups) | Ø6×3 mm NdFeB N52; two magnets per group stacked into a double layer, three groups make six pieces; reference part `Magnet_6x3.step` |

### Electronic parts

![Boards](/Imgs/Album/IMG_20261012_173948.jpg)

| Part | Qty | Notes |
|------|-----|-------|
| Main board | 1 | ESP32-S3 module, 3× TMAG3001, 10× WS2812B, status LED, two tactile keys, BOOT / RST |
| Power board (bottom board) | 1 | USB-C, AXP202, battery header, NTC header, power switch, board-to-board connector |
| Battery | 1 | 803160 3.7 V LiPo, 2200 mAh, with PH2.0 plug (NTC optional) |

For the soldered parts on the main and power boards, see the BOMs.

### Fasteners and tools

![Hardware](/Imgs/Guide/Hardware.jpg)

| Item | Qty | Where it goes |
|------|-----|---------------|
| M3x4x4 Brass heat-set nuts | 14 | Pressed into the knob cover (3), spring assembly (3), main shell (8) |
| M3×8 screws | 5 | Lock the diffuser, main board and weight |
| M3×12 screws | 5 | Lock the spring assembly onto the knob cover (3), lock the power board (2) |
| M3×16 screws | 4 | Lock the bottom cover |

The screws are M3 socket-head cap screws (hex socket cup head).

**⚠ Special note ⚠: none of the screws may be ferromagnetic (nickel-plated steel, for example); brass or aluminium screws are recommended.**

Tools: an M3 hex key driver, tweezers, and a press tool for inserting the heat-set nuts.

---

## 2. Assembly steps

Here's **[Assembling Animation](/Hardware/assembing_guide.mp4)**。

1. Turn the **knob cover upside down** and press the **3 brass nuts** into the three prepared holes. Press each one all the way down and keep it flat — no tilt.
2. Press **3 brass nuts** into the **spring assembly**. Seat the nut-equipped spring assembly into the knob cover, align the holes and tighten the **M3×12** screws.
3. Install the **three magnet groups** one by one into the knob assembly. Each group is a double layer made of two Ø6×3 mm magnets, six pieces in total. ⚠ Keep the **orientation of the three groups consistent** ⚠, and check that each group sits flat and fully seated. **The N pole facing the board is recommended.**
4. Turn the **main shell upside down** and press the **8 brass nuts** into the eight holes on the inside of the shell, all the way down, without tilting.
5. With the shell still upside down, drop the **diffuser** into its ring-shaped groove on the inside and press it flat into place.
6. Place the **two side buttons** (one left, one right) and clip them into the button openings on the sides of the shell.
7. Drop the **main board** onto its locating holes in the main shell. Make sure the two tactile keys line up with the side buttons and the LED strip faces the diffuser. Once the board sits flat, check that the buttons press smoothly and spring back.
8. Put in the **aluminium weight**, flat against the main board.
9. Take the **power board (bottom board)**, line up the board-to-board connector and the mounting points in the shell, and plug it onto the main board. Once the connector is fully seated and the board sits flat, tighten the two **M3×12** screws; there are also two **M3×8** screws on the opposite side to tighten. Check that the two buttons press smoothly and spring back.
10. Align the **knob assembly** from step 3 with the **main body**, bring them together along the axis and fasten them with 3 **M3×8** screws.
11. Plug the **battery** PH2.0 connector into the battery header on the power board. **Make sure the polarity is right** (connect the NTC plug too if present; if there is no NTC, remember to short SB1). Lay the battery into its place. Then fit the **power switch knob** onto the switch on the power board — its green face should point towards USB-C.
12. Align the holes and **fit the bottom cover**, then tighten the 4 **M3×16** screws.

The Orbi six-degree-of-freedom space mouse is now fully assembled. Connect USB-C power and check the indicator lighting, the keys and the knob.

## Related documents

- [Project overview](../README.md)
- [Hardware documentation](README.md)
- [Firmware and software documentation](../MCU%20Software/README.md)
