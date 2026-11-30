@echo off
rem OpenTricky custom maps: converts a Slopesmith map for OpenTricky.
rem See README.md in this folder (the tutorial).
rem
rem   Drag the map's .snowknife.zip (Slopesmith: Export) onto this file.
rem   The map is written to output\mods\maps\<map>. Copy that folder into
rem   mods\maps next to SSX Tricky.exe.
rem
rem   Needs your own game (never in the repository): the SSX Tricky Xbox disc image
rem   OpenTricky is set up with is found on its own (settings.ini). Without one,
rem   copy gari.big and snow.big from the game's data\models into xbox\ here.
rem   Needs Python 3 (python.org) with numpy and Pillow (installed here if missing).
rem   Reads, never writes: the files dropped and the game's course files.
setlocal
set "HERE=%~dp0"
set "OUT=%HERE%output\mods\maps"
set "XBOX=%HERE%xbox"
if not exist "%XBOX%\gari.big" if exist "%HERE%..\..\game\data\models\gari.big" set "XBOX=%HERE%..\..\game\data\models"
for /f %%t in ('powershell -NoProfile -Command "[DateTimeOffset]::Now.ToUnixTimeSeconds()"') do set "T0=%%t"

if "%~1"=="" goto usage

rem Python: the py launcher, then python on the PATH, then MSYS2's.
set "PY="
py -3 -c "import sys" >nul 2>&1 && set "PY=py -3"
if not defined PY python -c "import sys; sys.exit(sys.version_info[0] != 3)" >nul 2>&1 && set "PY=python"
if not defined PY if exist "C:\msys64\ucrt64\bin\python.exe" set "PY="C:\msys64\ucrt64\bin\python.exe""
if not defined PY goto nopython
%PY% -c "import numpy, PIL" >nul 2>&1 && goto havelibs
echo numpy / Pillow missing: installing them for this Python...
%PY% -m pip install --user numpy pillow
%PY% -c "import numpy, PIL" >nul 2>&1 || goto nolibs
:havelibs

if not exist "%OUT%" mkdir "%OUT%"
echo Converting...
echo.
%PY% "%HERE%converter\make_package.py" --auto "%OUT%" --xbox "%XBOX%" %*
set ERR=%ERRORLEVEL%
echo.
if "%ERR%"=="0" echo Done: copy the map's folder from "%OUT%" into mods\maps next to SSX Tricky.exe.
if not "%ERR%"=="0" echo Conversion failed (%ERR%). See the messages above.
goto finish

:usage
echo Drag the map's .snowknife.zip onto this file.
echo See README.md in this folder.
set ERR=2
goto finish
:nopython
echo Python 3 was not found. Install it from https://www.python.org/downloads/
echo (tick "Add python.exe to PATH"), then run this again.
set ERR=4
goto finish
:nolibs
echo numpy / Pillow could not be installed. Try:  %PY% -m pip install numpy pillow
set ERR=5
goto finish

:finish
for /f %%t in ('powershell -NoProfile -Command "[DateTimeOffset]::Now.ToUnixTimeSeconds()"') do set "T1=%%t"
if defined T0 if defined T1 set /a "DT=T1-T0"
if defined DT echo Time: %DT% s
pause
exit /b %ERR%
