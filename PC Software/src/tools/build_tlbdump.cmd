@echo off
chcp 65001 >nul
setlocal
set VCVARS="D:\Microsoft Visual Studio\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist %VCVARS% ( echo [x] vcvars not found & exit /b 1 )
call %VCVARS% >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0..\..\build"
cl /nologo /EHsc /std:c++20 /utf-8 /O2 /W3 ^
   ..\src\tools\tlbdump.cpp ^
   /link ole32.lib oleaut32.lib ^
   /OUT:tlbdump.exe
if errorlevel 1 exit /b 1
echo [ok] build\tlbdump.exe
