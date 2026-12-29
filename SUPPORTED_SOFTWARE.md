# Orbi Studio newest · 软件支持列表 / Supported software

| 软件 / Application | 接入方式 | Integration |
| --- | --- | --- |
| SOLIDWORKS (SW) | 专用 COM 插件 | Dedicated COM add-in |
| Autodesk Fusion | navlib 适配层 | navlib shim |
| CATIA V5-6R2020 (P3) | Studio 管理的本机 Magellan RPC bridge，自动配置并备份 CATEnv | Studio-managed local Magellan RPC bridge with CATEnv setup and backup |
| Blender | [Orbi 3D Mouse 插件](PC%20Software/src/plugins/blender/README.md)，通过共享内存接收六轴数据 | [Orbi 3D Mouse add-on](PC%20Software/src/plugins/blender/README.md) with six-axis input via shared memory |
| KiCad | navlib 适配层 | navlib shim |
| 嘉立创 EDA 专业版 (LCEDA Pro / EasyEDA Pro) | [扩展](PC%20Software/src/plugins/lceda/README.md)通过本机 WebSocket 连接，支持原理图、PCB 和 3D 预览 | [Extension](PC%20Software/src/plugins/lceda/README.md) with a local WebSocket connection for schematics, PCB layouts and 3D previews |
| Adobe Photoshop (PS) 25.0+ | [UXP 插件](PC%20Software/src/plugins/adobe/README.md#photoshop)，支持连续缩放视图 | [UXP plugin](PC%20Software/src/plugins/adobe/README.md#photoshop) for continuous view zoom |
| Adobe Premiere Pro (PR) 25.6+ | [UXP 插件](PC%20Software/src/plugins/adobe/README.md#premiere-pro)，支持移动播放头、滚动轨道和缩放时间轴 | [UXP plugin](PC%20Software/src/plugins/adobe/README.md#premiere-pro) for playhead movement, track scrolling and timeline zoom |
| Bambu Studio | 键鼠模拟 | Keyboard and mouse emulation |

**Adobe 插件设置**  
安装插件后，重启对应的 Adobe 应用，并在 Orbi Studio 中开启 WebSocket 桥接。

**Adobe plugin setup**  
After installing the plugin, restart the Adobe application and enable the WebSocket bridge in Orbi Studio.

**CATIA setup**  
在 Orbi Studio「应用集成」中选择 `CNEXT.exe` 并安装 CATIA 集成。保持 Orbi Studio 运行后启动 CATIA。若 3DxWare 占用了 Magellan 控制器通道，请先退出相关服务。移除集成时 Studio 会恢复原 CATEnv 配置。

**CATIA setup**  
In Orbi Studio's Application Integrations, select `CNEXT.exe` and install the CATIA integration. Keep Orbi Studio running before launching CATIA. If 3DxWare occupies the Magellan controller channel, exit its service first. Removing the integration restores the original CATEnv configuration.
