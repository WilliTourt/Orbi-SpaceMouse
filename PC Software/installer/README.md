# Orbi Studio Windows installer

Run the following commands from the software directory after installing Inno Setup 6.

```powershell
.\build.cmd
powershell -NoProfile -ExecutionPolicy Bypass -File .\installer\package.ps1
```

The package is written to build/installer. The version comes from CMake. On machines with a different Inno Setup location, pass -Iscc with the path to ISCC.exe.

For updates, create a stable GitHub Release tagged vX.Y.Z and attach OrbiStudio-X.Y.Z-windows-x64-setup.exe. In Orbi Studio, open Device Management and select 检查更新. If a newer package exists, the app offers a browser download. Running the installer upgrades the existing installation in place.

Setup requests administrator approval, installs under Program Files and registers the 64-bit Orbi 3D Mouse add-in for SolidWorks. Open Tools > Add-Ins in SolidWorks to enable it for your user. Use Windows Installed apps to uninstall. The uninstaller removes the machine-wide add-in registration and preserves your Orbi Studio settings and profiles.

If you installed the earlier per-user setup, uninstall that copy from Windows Installed apps before running the machine-wide installer.

For a development build, close SolidWorks and run the following from an elevated 64-bit PowerShell in the software directory. Add /u to regsvr32 to unregister the development DLL before moving it or switching to the installer build.

    regsvr32.exe (Resolve-Path '.\build\Orbi-SolidWorks.dll').Path
