@echo off
chcp 65001 >nul
REM ============================================================
REM  启用 TDxInput 兼容层
REM
REM  作用：让那些「只认 3Dconnexion」的软件把 Orbi 当成它们的 3D 鼠标。
REM  范围：只写 HKCU（当前用户），不需要管理员，随时可以撤销。
REM  前提：OrbiStudio.exe 要在跑（它才是数据源）。
REM ============================================================

setlocal
set DLL=%~dp0build\OrbiTdxInput.dll

if not exist "%DLL%" (
    echo [x] 找不到 %DLL%
    echo     先跑 build.cmd
    exit /b 1
)

regsvr32.exe /s "%DLL%"
if errorlevel 1 (
    echo [x] 注册失败
    exit /b 1
)

echo [ok] 已接管 TDxInput 入口
echo      DLL: %DLL%
echo      生效范围: 当前用户
echo      撤销用: unregister-tdx.cmd
echo.
echo 提示：已经在运行的程序不会自动换人，需要重启那个程序。
endlocal
