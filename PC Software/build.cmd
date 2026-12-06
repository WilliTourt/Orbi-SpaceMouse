@echo off
chcp 65001 >nul
setlocal

REM ---------------------------------------------------------------
REM  Build Orbi Studio (Qt Widgets / MSVC 2022 / Ninja)
REM  Usage: build.cmd          -> Release
REM         build.cmd debug    -> Debug
REM ---------------------------------------------------------------

set VCVARS="D:\Microsoft Visual Studio\Community\VC\Auxiliary\Build\vcvars64.bat"
set VSCMAKE=D:\Microsoft Visual Studio\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin
set VSNINJA=D:\Microsoft Visual Studio\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja

if not exist %VCVARS% (
    echo [x] vcvars64.bat not found
    exit /b 1
)

set PATH=%VSCMAKE%;%VSNINJA%;%PATH%
call %VCVARS% >nul
if errorlevel 1 (
    echo [x] vcvars failed
    exit /b 1
)

set BUILD_TYPE=Release
if /I "%~1"=="debug" set BUILD_TYPE=Debug

cd /d "%~dp0"

echo.
echo === configure (%BUILD_TYPE%) ===
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=%BUILD_TYPE%
if errorlevel 1 goto :fail

echo.
echo === build ===
cmake --build build
if errorlevel 1 goto :fail

echo.
echo [ok] build\OrbiStudio.exe
exit /b 0

:fail
echo.
echo [x] build failed
exit /b 1
