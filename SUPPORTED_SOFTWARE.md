# Orbi Studio newest · 软件支持列表 / Supported software

以下为 Orbi Studio v1.8.0 的支持与验证范围。 / Support and tested scope for Orbi Studio v1.8.0.

| 软件 / Application | 接入方式 | Integration |
| --- | --- | --- |
| SOLIDWORKS (SW) | 专用 COM 插件 | Dedicated COM add-in |
| Autodesk Fusion 360 | 原生 navlib 适配层 `TDxNavLib.dll`，共享内存直连 | Native navlib shim `TDxNavLib.dll` reading shared memory |
| CATIA V5-6R2020 (P3) | Studio 管理的本机 Magellan RPC bridge；自动配置并备份/恢复 CATEnv，安装时处理 3DxWare 服务占用 | Studio-managed local Magellan RPC bridge with CATEnv setup, backup/restore and automatic 3DxWare service handling |
| Siemens NX 2312 | 原生 NXOpen 插件 `OrbiNX.dll`；共享内存输入，`View::Concatenate` 单次提交旋转/平移/缩放 | Native NXOpen add-in `OrbiNX.dll`; shared-memory input with atomic `View::Concatenate` updates |
| Blender | [Orbi 3D Mouse 插件](PC%20Software/src/plugins/blender/README.md)，通过共享内存接收六轴数据 | [Orbi 3D Mouse add-on](PC%20Software/src/plugins/blender/README.md) with six-axis input via shared memory |
| KiCad | navlib 适配层 | navlib shim |
| 嘉立创 EDA 专业版 (LCEDA Pro / EasyEDA Pro) | [扩展](PC%20Software/src/plugins/lceda/README.md)通过本机 WebSocket 连接，支持原理图、PCB 和 3D 预览 | [Extension](PC%20Software/src/plugins/lceda/README.md) with a local WebSocket connection for schematics, PCB layouts and 3D previews |
| Adobe Photoshop (PS) 25.0+ | [UXP 插件](PC%20Software/src/plugins/adobe/README.md)，支持连续缩放视图 | [UXP plugin](PC%20Software/src/plugins/adobe/README.md) for continuous view zoom |
| Adobe Premiere Pro (PR) 25.6+ | [UXP 插件](PC%20Software/src/plugins/adobe/README.md)，支持移动播放头、滚动轨道和缩放时间轴 | [UXP plugin](PC%20Software/src/plugins/adobe/README.md) for playhead movement, track scrolling and timeline zoom |
| Bambu Studio | 键鼠模拟 | Keyboard and mouse emulation |

## 设置 / Setup

**Adobe Photoshop / Premiere Pro**  
在 Orbi Studio「应用集成」中安装插件后重启对应软件，并保持 WebSocket 桥接开启。  
Install the plugin from Orbi Studio's Application Integrations, restart the Adobe application and keep the WebSocket bridge enabled.

**CATIA V5-6R2020**  
在「应用集成」中安装 CATIA 集成并保持 Orbi Studio 运行，然后启动 CATIA。首次安装会自动停止占用 Magellan 控制器通道的 3DxWare 进程并禁用相关服务自启动；移除集成时恢复原 CATEnv 配置和服务启动类型。  
Install the CATIA integration in Application Integrations and keep Orbi Studio running before launching CATIA. Setup stops the 3DxWare process occupying the Magellan controller channel and disables service auto-start; removing the integration restores the original CATEnv and service startup type.

**Siemens NX 2312**  
在「应用集成」中选择 `ugraf.exe` 并安装。安装器会写入 HKCU 用户环境变量和 `ugii_env.dat`；完全退出所有 NX 进程后，从桌面或开始菜单重新启动，并保持 Orbi Studio 运行。移除集成会恢复原环境文件和原用户环境变量。  
Select `ugraf.exe` in Application Integrations and install. Setup writes the HKCU user environment variables and `ugii_env.dat`; fully exit NX, relaunch it from the desktop or Start menu and keep Orbi Studio running. Removing the integration restores the original environment file and user variables.

**嘉立创 EDA 专业版 / LCEDA Pro**  
在扩展管理器中导入并启用 `Orbi-LCEDA-Pro.eext`，允许外部交互，并保持 Orbi Studio 的 WebSocket 桥接开启。  
Import and enable `Orbi-LCEDA-Pro.eext` in Extension Manager, allow external interaction and keep Orbi Studio's WebSocket bridge enabled.
