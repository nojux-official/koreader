@echo off
rem Win32 network-stack verification harness launcher (see network_fix_plan.md section 7).
rem
rem Runs the spec from the *install root* so all CWD-relative paths
rem (data/ca-bundle.crt, libs/*.dll) resolve correctly. Just double-click it
rem or invoke it from a cmd window sitting next to a staged release.

setlocal
cd /d "%~dp0"

if not exist luajit.exe (
    echo netcheck: luajit.exe not found next to this script.
    echo Run it from the KOReader win32 install root.
    exit /b 2
)
if not exist spec\unit\win32_net_spec.lua (
    echo netcheck: spec\unit\win32_net_spec.lua missing.
    echo Re-stage the release ^(stage.sh places the spec^).
    exit /b 2
)

luajit.exe spec\unit\win32_net_spec.lua
set RC=%ERRORLEVEL%
if "%~1"=="" pause
exit /b %RC%
