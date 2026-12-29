# Orbi Studio Windows 安装包

需要 Inno Setup 6。在 `software` 目录下执行：

```powershell
.\build.cmd
powershell -NoProfile -ExecutionPolicy Bypass -File .\installer\package.ps1
```

输出在 `build\installer\OrbiStudio-<版本>-windows-x64-setup.exe`，版本取自 CMake。Inno Setup 不在默认位置时给脚本传 `-Iscc <ISCC.exe路径>`。

发布更新时创建 `vX.Y.Z` GitHub Release 并上传安装包；Orbi Studio 的「设备管理 → 检查更新」会检查 Release。安装程序需要管理员权限，会注册 SolidWorks 插件（在 SolidWorks 的「工具 → 插件」中启用）；卸载请在 Windows 的已安装应用里操作，用户配置和档案会保留。
