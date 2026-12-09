@echo off
rem Windows launcher for the KOReader win32 port.
rem
rem Mirrors platform/common/koreader.sh:
rem   * always runs with the install directory as the working directory,
rem   * canonicalizes file arguments *before* the directory change,
rem   * restarts while the exit code is 85 (KOReader's "restart in place").
rem
rem Configuration lives next to the application (portable) unless
rem `KO_HOME` is already set, or an `installed.flag` marker sits in the
rem install directory (written by the installer), in which case the
rem per-user %APPDATA%\koreader directory is used.

setlocal EnableExtensions EnableDelayedExpansion

set "KOREADER_DIR=%~dp0"

rem --- Canonicalize non-option arguments so we can change directory. ---
set "ARGS="
:arg_loop
if "%~1"=="" goto arg_done
set "A=%~1"
if not "!A!"=="" if exist "!A!" for %%F in ("!A!") do set "A=%%~fF"
set ARGS=!ARGS! "!A!"
shift
goto arg_loop
:arg_done

rem --- We're always starting from our working directory. ---
cd /d "%KOREADER_DIR%"
if errorlevel 1 (
    echo koreader: cannot enter "%KOREADER_DIR%" 1>&2
    exit /b 1
)

rem --- Lua modules, DLLs and `./sdcv`-style helpers are all relative. ---
set "PATH=%CD%;%CD%\libs;%PATH%"

rem --- Installed mode: keep writable data out of Program Files. ---
if not defined KO_HOME if exist "%KOREADER_DIR%installed.flag" set "KO_HOME=%APPDATA%\koreader"

if not exist "%CD%\luajit.exe" (
    echo koreader: luajit.exe not found in "%CD%" 1>&2
    exit /b 1
)

set "RETURN_VALUE=85"
:run_loop
luajit.exe reader.lua !ARGS!
set "RETURN_VALUE=!ERRORLEVEL!"
rem Do not restart with saved arguments.
set "ARGS="
if "!RETURN_VALUE!"=="85" goto run_loop

exit /b !RETURN_VALUE!
