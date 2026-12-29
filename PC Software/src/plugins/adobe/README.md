# Orbi Adobe 插件

Photoshop 与 Premiere Pro 的 UXP 面板，从本机回环 `localhost:29470` 读取 Orbi Studio 的轴数据。

- 安装：Orbi Studio → 应用集成 → Adobe 插件「安装 / 修复」，重启宿主软件并开启 Studio 的 WebSocket 桥接。
- Photoshop：需要 25.0 及以上；打开「Orbi Navigation」面板。Z 轴控制连续缩放。
- Premiere Pro：需要 25.6 及以上；`窗口 → UXP Plugins → Orbi Premiere Navigation → Orbi Navigation`。X 移动播放头，Y 滚动轨道，Z 缩放时间线（鼠标放在时间线片段区域），对应 Ctrl+滚轮 / Alt+滚轮。
- 构建：在 `software` 目录执行 `powershell -NoProfile -ExecutionPolicy Bypass -File .\installer\package-adobe.ps1`，安装包也会包含两个 `.ccx`。
