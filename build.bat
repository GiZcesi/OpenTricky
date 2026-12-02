@echo off
rem SPDX-License-Identifier: GPL-3.0-only
rem OpenTricky -- build from your own SSX Tricky (USA) Xbox disc image.
rem   build.bat "C:\path\to\SSX Tricky (USA).iso"
rem   (or drag the .iso onto this file)
rem Needs MSYS2 (https://www.msys2.org/) -- see docs/building.md.
setlocal
rem Build timer: from opening this file to the end of the build.
set "T0_CLOCK=%TIME%"
for /f %%t in ('powershell -NoProfile -Command "[DateTimeOffset]::Now.ToUnixTimeSeconds()"') do set "T0=%%t"
set "MSYS2=%MSYS2_ROOT%"
if "%MSYS2%"=="" set "MSYS2=C:\msys64"
if not exist "%MSYS2%\usr\bin\bash.exe" (
  echo MSYS2 not found in %MSYS2%.
  echo Install it from https://www.msys2.org/ or set MSYS2_ROOT to its folder.
  pause
  exit /b 1
)
rem With no disc image, rebuild from the files already extracted (game_files).
if "%~1"=="" if not exist "%~dp0game_files\default.xbe" (
  echo usage: build.bat "C:\path\to\SSX Tricky (USA).iso"
  pause
  exit /b 2
)
set "MSYSTEM=UCRT64"
set "CHERE_INVOKING=1"
cd /d "%~dp0"
rem No ( ) block here: the disc image path usually has brackets in it.
if "%~1"=="" goto noiso
"%MSYS2%\usr\bin\bash.exe" -lc "./build.sh \"$(cygpath -m '%~f1')\""
goto built
:noiso
"%MSYS2%\usr\bin\bash.exe" -lc "./build.sh"
:built
set ERR=%ERRORLEVEL%
if not "%ERR%"=="0" echo Build failed (%ERR%). See the messages above.
for /f %%t in ('powershell -NoProfile -Command "[DateTimeOffset]::Now.ToUnixTimeSeconds()"') do set "T1=%%t"
if defined T0 if defined T1 (
  set /a "DT=T1-T0"
  set /a "DM=(T1-T0)/60"
  set /a "DS=(T1-T0)%%60"
)
echo.
echo Started  %T0_CLOCK%
echo Finished %TIME%
if defined DM call echo Build time: %%DM%% min %%DS%% s  (%%DT%% s)
pause
exit /b %ERR%
