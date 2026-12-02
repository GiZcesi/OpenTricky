@echo off
rem OpenTricky custom maps: converts a Slopesmith map for OpenTricky.
rem See README.md in this folder (the tutorial).
rem
rem   Drag onto this file:
rem     - the map's .snowknife.zip (Slopesmith: Export, the map's archive), or
rem     - its "Snowknife - Mod Manager" export (.snowknife), alone or together
rem       with the .snowknife.zip (which carries the title, author, description
rem       and title image).
rem   The map is written to output\mods\maps\<map>. Copy that folder into
rem   mods\maps next to SSX Tricky.exe.
rem
rem   This folder holds (none of it in the repository: your own copies):
rem     xbox\gari.big      from your OpenTricky install: game\data\models\gari.big
rem     snowknife\         Snowknife (Windows build), only for .snowknife.zip
rem     ps2\*.iso          SSX Tricky PS2 (USA), only for .snowknife.zip
rem   Needs Python 3 (python.org) with numpy (installed here if missing).
rem   Reads, never writes: the files dropped, gari.big and the PS2 ISO.
setlocal
set "HERE=%~dp0"
set "OUT=%HERE%output\mods\maps"
set "WORK=%HERE%work"
set "DONOR=%HERE%xbox\gari.big"
if not exist "%DONOR%" if exist "%HERE%..\..\game\data\models\gari.big" set "DONOR=%HERE%..\..\game\data\models\gari.big"
set "SK=%HERE%snowknife\snowknife.exe"
set "PS2ISO="
for %%f in ("%HERE%ps2\*.iso") do set "PS2ISO=%%~ff"
for /f %%t in ('powershell -NoProfile -Command "[DateTimeOffset]::Now.ToUnixTimeSeconds()"') do set "T0=%%t"

if "%~1"=="" goto usage
if not exist "%DONOR%" goto nodonor

rem Python: the py launcher, then python on the PATH, then MSYS2's.
set "PY="
py -3 -c "import sys" >nul 2>&1 && set "PY=py -3"
if not defined PY python -c "import sys; sys.exit(sys.version_info[0] != 3)" >nul 2>&1 && set "PY=python"
if not defined PY if exist "C:\msys64\ucrt64\bin\python.exe" set "PY="C:\msys64\ucrt64\bin\python.exe""
if not defined PY goto nopython
%PY% -c "import numpy" >nul 2>&1 && goto havenumpy
echo numpy is missing: installing it for this Python...
%PY% -m pip install --user numpy
%PY% -c "import numpy" >nul 2>&1 || goto nonumpy
:havenumpy

if not exist "%OUT%" mkdir "%OUT%"
echo Converting...
echo.
%PY% "%HERE%converter\make_package.py" --auto "%OUT%" --xsf-donor "%DONOR%" %*
set ERR=%ERRORLEVEL%
if "%ERR%"=="10" goto snowknife
:converted
echo.
if "%ERR%"=="0" echo Done: copy the map's folder from "%OUT%" into mods\maps next to SSX Tricky.exe.
if not "%ERR%"=="0" echo Conversion failed (%ERR%). See the messages above.
goto finish

:snowknife
rem Only the map's .snowknife.zip: Snowknife builds its PS2 course first.
if not exist "%SK%" goto nosk
if not defined PS2ISO goto noiso
if not exist "%WORK%" mkdir "%WORK%"
if exist "%WORK%\Maps\TRICKY_GARI" goto imported
echo [Snowknife] Reading the Garibaldi course from the PS2 ISO (once)...
"%SK%" import "%PS2ISO%" GARI "%WORK%\Maps\TRICKY_GARI" > "%WORK%\import.log" 2>&1
:imported
if exist "%WORK%\course-ps2.zip" del "%WORK%\course-ps2.zip"
echo [Snowknife] Building the course...
"%SK%" repack "%PS2ISO%" GARI "%WORK%\Maps\TRICKY_GARI" "%~f1" "%WORK%\course-ps2.zip" --mod-manager --texture-type2 --bare-slot > "%WORK%\repack.log" 2>&1
if not exist "%WORK%\course-ps2.zip" goto skfailed
echo [Convert] Converting for OpenTricky...
%PY% "%HERE%converter\make_package.py" --auto "%OUT%" --xsf-donor "%DONOR%" "%WORK%\course-ps2.zip" %*
set ERR=%ERRORLEVEL%
goto converted

:usage
echo Drag the map's .snowknife.zip (or its "Snowknife - Mod Manager" .snowknife) onto this file.
echo See README.md in this folder.
set ERR=2
goto finish
:nodonor
echo gari.big not found. Copy game\data\models\gari.big from your OpenTricky install into:
echo   "%HERE%xbox\"
set ERR=3
goto finish
:nopython
echo Python 3 was not found. Install it from https://www.python.org/downloads/
echo (tick "Add python.exe to PATH"), then run this again.
set ERR=4
goto finish
:nonumpy
echo numpy could not be installed. Try:  %PY% -m pip install numpy
set ERR=5
goto finish
:nosk
echo A .snowknife.zip needs Snowknife: put the Windows build (snowknife.exe and its files) in
echo   "%HERE%snowknife\"
echo or export the map from Slopesmith with "Snowknife - Mod Manager" and drop that .snowknife instead.
set ERR=6
goto finish
:noiso
echo A .snowknife.zip needs the SSX Tricky PS2 (USA) ISO: put it in
echo   "%HERE%ps2\"
echo or export the map from Slopesmith with "Snowknife - Mod Manager" and drop that .snowknife instead.
set ERR=7
goto finish
:skfailed
echo Snowknife could not build the course. Its log: "%WORK%\repack.log"
set ERR=8
goto finish

:finish
for /f %%t in ('powershell -NoProfile -Command "[DateTimeOffset]::Now.ToUnixTimeSeconds()"') do set "T1=%%t"
if defined T0 if defined T1 set /a "DT=T1-T0"
if defined DT echo Time: %DT% s
pause
exit /b %ERR%
