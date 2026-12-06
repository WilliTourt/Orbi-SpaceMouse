@echo off
chcp 65001 >nul
REM ============================================================
REM  让开 RPC 端点（一次性，需要管理员）
REM
REM  3Dconnexion 有个 Broker 服务常驻，占着 Orbi 要用的那个
REM  RPC 端点（Magellan3DController）。它不停，Orbi 就接不上。
REM
REM  这个脚本做两件事：
REM    1. 停止该服务
REM    2. 把它的启动类型改成「手动」，重启后不会再自己爬起来
REM
REM  想恢复原状：以管理员运行  sc config Mgl3DCtlrRPCService start= auto
REM              然后              sc start Mgl3DCtlrRPCService
REM ============================================================

net session >nul 2>&1
if errorlevel 1 (
    echo.
    echo   [!] 需要管理员权限。请右键这个文件 -^> 以管理员身份运行
    echo.
    pause
    exit /b 1
)

echo 停止 3Dconnexion Broker 服务...
sc stop Mgl3DCtlrRPCService
echo.
echo 改为手动启动（重启后不再自动占位）...
sc config Mgl3DCtlrRPCService start= demand
echo.

sc query Mgl3DCtlrRPCService | findstr /i "STATE"
echo.
echo [ok] 端点已让开。现在可以开 OrbiStudio + 目标软件了。
echo.
pause
