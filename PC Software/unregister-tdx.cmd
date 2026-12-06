@echo off
chcp 65001 >nul
REM ============================================================
REM  停用 TDxInput 兼容层
REM
REM  把系统里那个入口还给原来的实现（如果装过 3DxWare 就是它的）。
REM  只删 HKCU 下我们自己写的那几个键，不碰 HKLM。
REM ============================================================

setlocal
set DLL=%~dp0build\OrbiTdxInput.dll

if exist "%DLL%" (
    regsvr32.exe /s /u "%DLL%"
)

REM 兜底：regsvr32 找不到 DLL 时（比如已经被删了），直接清键
for %%G in (
    "{82C5AB54-C92C-4D52-AAC5-27E25E22604C}"
    "{85004B00-1AA7-4777-B1CE-8427301B942D}"
    "{25BBE090-583A-4903-A61B-D0EC629AC4EC}"
    "{740A7479-C7C1-44DA-8A84-B5DE63C78B32}"
    "{512A6C3E-3010-401B-8623-E413E2ACC138}"
    "{1A960ECE-0E57-4A68-B694-8373114F1FF4}"
    "{82361188-13A6-4A86-B5A5-E69C44234B28}"
    "{80215DFA-2B8E-4E4E-AAD5-AC2BE751B61B}"
) do (
    reg delete "HKCU\Software\Classes\CLSID\%%~G" /f >nul 2>&1
)

for %%P in (
    "TDxInput.Device" "TDxInput.Sensor" "TDxInput.Keyboard" "TDxInput.Vector3D"
    "TDxInput.AngleAxis" "TDxInput.TDxInfo" "TDxInput.IActionNode" "TDxInput.IActionImage"
) do (
    reg delete "HKCU\Software\Classes\%%~P" /f >nul 2>&1
)

echo [ok] 已停用 TDxInput 兼容层，入口恢复原状
endlocal
