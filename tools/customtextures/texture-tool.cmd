@echo off
rem OpenTricky texture tool: browse the game's textures, export them, import
rem your edited pictures and save a package for mods\skins, mods\boards or mods\ui.
rem See README.md in this folder (the tutorial).
rem
rem   Double-click to open the window. It asks for your SSX Tricky (USA) Xbox
rem   disc image the first time (or finds the one OpenTricky is set up with).
rem   Needs Python 3 (python.org) with numpy and Pillow (installed here if missing).
rem   Reads, never writes: the disc image.
setlocal
set "HERE=%~dp0"

rem Python: the py launcher, then python on the PATH, then MSYS2's.
set "PY="
py -3 -c "import sys, tkinter" >nul 2>&1 && set "PY=py -3"
if not defined PY python -c "import sys, tkinter; sys.exit(sys.version_info[0] != 3)" >nul 2>&1 && set "PY=python"
if not defined PY if exist "C:\msys64\ucrt64\bin\python.exe" set "PY="C:\msys64\ucrt64\bin\python.exe""
if not defined PY goto nopython

%PY% -c "import numpy, PIL" >nul 2>&1 && goto ready
echo numpy and Pillow are needed: installing them for this Python...
%PY% -m pip install --user numpy pillow
%PY% -c "import numpy, PIL" >nul 2>&1 || goto nolibs
:ready

%PY% "%HERE%texturetool.py" %*
if errorlevel 1 pause
exit /b %ERRORLEVEL%

:nopython
echo Python 3 (with tkinter) was not found. Install it from https://www.python.org/downloads/
echo (tick "Add python.exe to PATH" and keep "tcl/tk and IDLE" ticked), then run this again.
pause
exit /b 4
:nolibs
echo numpy and Pillow could not be installed. Try:  %PY% -m pip install numpy pillow
pause
exit /b 5
