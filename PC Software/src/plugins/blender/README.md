# Orbi 3D Mouse（Blender）

Windows / Blender 4.5 插件，从 `Local\OrbiRuntime` 共享内存读取 Orbi Studio 处理后的六轴数据。

## 安装

1. Orbi Studio 保持运行并连接设备。
2. Blender → Edit → Preferences → Add-ons → Install from Disk，选择 `software\build\Orbi-3D-Mouse.zip`，启用 **Orbi 3D Mouse**。
3. 在 3D 视图按 `N` 打开 Orbi 面板；Studio 顶部选择 Blender 后调六轴死区、灵敏度、反相。

## 使用

- `Enable Orbi control`：启用接管；关闭后恢复 Blender 原生 NDOF 导航。
- 导航模式：`Orbit`（绕观察中心）、`Free`（视图局部坐标平移）、`Trackball`、`Turntable`（保持水平，忽略滚转）。
- `Show orbit center`：显示旋转中心，默认开启。

支持普通 3D 视图；相机视图、四分视图子区域、飞行/步行模式未适配。插件会消费 NDOF 事件，可能受其它插件或自定义快捷键影响。
