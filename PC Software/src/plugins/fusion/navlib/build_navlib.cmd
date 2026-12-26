@echo off
chcp 65001 >nul
rem Build the Fusion navlib without overwriting the KiCad payload.
set VCVARS=D:\Microsoft Visual Studio\Community\VC\Auxiliary\Build\vcvars64.bat
if not exist "%VCVARS%" (
  echo vcvars64.bat not found: %VCVARS%
  exit /b 1
)
call "%VCVARS%" >nul
cd /d "%~dp0"
if not exist "..\..\..\..\build\plugins\fusion" mkdir "..\..\..\..\build\plugins\fusion"
cl /nologo /LD /MT /std:c++20 /utf-8 /O2 /EHsc /I . /I navlib OrbiNavLib.cpp ^
  /link /DEF:TDxNavLib.def winmm.lib user32.lib ^
  /OUT:"..\..\..\..\build\plugins\fusion\TDxNavLib.dll" /IMPLIB:"..\..\..\..\build\plugins\fusion\TDxNavLib.lib"
if errorlevel 1 exit /b 1
echo [ok] built ..\..\..\..\build\plugins\fusion\TDxNavLib.dll
