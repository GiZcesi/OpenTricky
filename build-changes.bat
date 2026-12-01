@echo off
rem SPDX-License-Identifier: GPL-3.0-only
rem OpenTricky -- quick rebuild: only what changed in port/src (and the launcher).
rem   build-changes.bat
rem Skips reading the disc image. The game is translated again only when the
rem hooks into it changed (it notices by itself); otherwise the translated
rem code (port/src/recomp/gen) and the build folder from the last build.bat are
rem reused, so only the changed files are compiled. Use build.bat for a full
rem build (the first one, a new hook into the game's code, or a release).
setlocal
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
cd /d "%~dp0"
if not exist "port\build\CMakeCache.txt" goto full
if not exist "port\src\recomp\gen" goto full
if not exist "dist\OpenTricky" goto full
set "MSYSTEM=UCRT64"
set "CHERE_INVOKING=1"
"%MSYS2%\usr\bin\bash.exe" -lc "set -e; H=$(grep -h 'xbox_va == 0x.*return hook_' port/src/*.c | sha1sum | cut -c1-40); if [ \"$(cat port/build/.hooks 2>/dev/null)\" != \"$H\" ]; then echo '== the game hooks changed: translating the game again (about 3 minutes)'; PYTHON=python bash port/tools/fork_regen.sh; echo $H > port/build/.hooks; fi; echo '== compiling the changes'; cmake --build port/build -j $(nproc); if [ -f port/build-launcher/CMakeCache.txt ]; then cmake --build port/build-launcher -j $(nproc); cp port/build-launcher/OpenTricky.exe dist/OpenTricky/; fi; cp 'port/build/SSX Tricky.exe' dist/OpenTricky/; echo; echo 'Done: dist/OpenTricky/SSX Tricky.exe updated.'"
set ERR=%ERRORLEVEL%
if not "%ERR%"=="0" echo Build failed (%ERR%). See the messages above.
goto timer
:full
echo No earlier full build here: run build.bat first.
set ERR=3
:timer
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
