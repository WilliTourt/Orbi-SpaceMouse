# Orbi 3D Mouse

Windows 上的 Blender 4.5 插件，接收 Orbi Studio 的六轴处理结果。

## 安装

1. 启动 Orbi Studio 并连接设备。
2. 在 Blender 的 Edit → Preferences → Add-ons 中选择 Install from Disk。
3. 选择 software/build/Orbi-3D-Mouse.zip 并启用 Orbi 3D Mouse。
4. 在 3D 视图按 N，打开 Orbi 面板。
5. 在 Orbi Studio 顶部选择 Blender 后调整六轴死区、灵敏度、反相和扩展输出。Blender 在前台时使用这组参数。

插件使用 Windows 的 Local\OrbiRuntime 共享内存，与 Orbi Studio 保持相同权限级别运行。

## 控制

- Enable Orbi control 启用接管。停用时恢复 Blender 原生 NDOF 导航。
- Orbit 围绕当前观察中心旋转，深度轴调节观察距离。
- Free 在视图局部坐标系中移动观察中心。
- Trackball 允许三个方向的旋转。
- Turntable 使用世界竖直方向维持水平，忽略滚转轴。
- Show orbit center 显示实际旋转中心的三维浅青色球环，遮挡部分淡显，默认启用。

灵敏度、死区和轴反相由 Orbi Studio 处理。插件使用独立的视图计算，图中的 Blender NDOF 偏好仅用于 Blender 原生导航。

插件通过可卸载的附加快捷键消费 NDOF_MOTION 事件，覆盖普通编辑器中的原生运动绑定。该接管影响所有空间鼠标。启用时即使 Orbi Studio 尚未连接，也持续接管，面板显示连接状态。

## 第一版范围

支持普通 3D 视图。定时器优先使用上下文中的 3D 视图，否则使用当前窗口的第一个 3D 视图。相机视图、四分视图的独立子区域、飞行／步行模式和自动观察中心尚待适配。自定义快捷键及其他插件的 NDOF 处理可能影响接管优先级。

已验证 Blender 4.5.0 Alpha 中注册／卸载、运动绑定优先级、共享内存读取和基础视图数学。设备实际运动方向、连续导航手感和其他 Blender 版本仍需实机测试。

