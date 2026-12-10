@echo off
REM release.cmd - bump version, build, package
REM
REM Usage:
REM     release.cmd 1.1.1
REM     release.cmd 1.2.0 -DryRun
REM     release.cmd 1.2.0 -NoPackage
REM
REM Keep this file pure ASCII. cmd.exe re-parses a batch file after chcp,
REM and non-ASCII bytes in comments get mangled into fake commands.

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0release.ps1" %*
