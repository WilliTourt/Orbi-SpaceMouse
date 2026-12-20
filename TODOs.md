# Orbi TODOs

## 固件 / Firmware

- [ ] 多主机。目前 BLE 只记住最新绑定的一台主机；计划支持多个主机。
      Multi host. BLE currently remembers only the newest bonded host; support for multiple bonded hosts is planned.
- [ ] OTA。分区表已经预留 `ota_0` `ota_1` 两个应用槽，但尚未实现。
      The partition table already reserves `ota_0` `ota_1`, but OTA firmware update is not implemented yet.
- [ ] 低功耗。电源管理里的 LP 模式、RTC 唤醒、深睡尚未实现。
      LP mode, RTC wake-up and deep sleep are not implemented in the power manager.
- [ ] 中断驱动。TMAG3001 目前是轮询采样，考虑改为数据就绪中断；AXP202 的中断路径已存在，也仍有可整理之处。
      TMAG3001 sensors are polled; data-ready interrupts are under consideration. The AXP202 interrupt path exists but can still be tidied.
- [ ] 配置通道加锁。`CfgRW` 被 SYS、`nimble_host`、`tinyusb_device` 三个任务访问且没有互斥锁。
      Lock the cfg channel. `CfgRW` is touched by the SYS, `nimble_host` and `tinyusb_device` tasks without a mutex; `_blob`
      `_status` could in theory be read mid-rebuild.
- [ ] CDC 与 DFU 在更新计划中。
      CDC and DFU are on the update plan.
- [ ] 灯效。`RainbowSpin` 和倾斜响应动画优化。
      Lighting effects: The `RainbowSpin` animation and more user effects are still marked TODO in `led.cpp`

---

## Orbi Studio

- [ ] 支持更多平台，macOS 和 Linux 当前不支持。
      More platforms. macOS and Linux are not supported.
- [ ] 桌面集成持续更新
      More desktop integrations

---

## 硬件与机械 / Hardware and mechanics

- 暂无计划。
  No further plan for now.

---

## 文档 / Documentation

- [ ] README `Docs TODO: List a effect table`，需要补一张用户效果与系统效果对照表。
      a table of user effects and system effects is needed.
