@echo off
setlocal
cd /d "%~dp0"
where g++ >nul 2>nul
if errorlevel 1 goto nogcc
g++ -dumpmachine | findstr /c:"w64-mingw32" >nul
if errorlevel 1 goto oldgcc
echo Building...
windres resource.rc -O coff -o resource.res > build.log 2>&1
if errorlevel 1 goto failed
g++ -std=c++17 -Os -s -static -mwindows -DUNICODE -D_UNICODE replay.cpp resource.res -o Replay.exe -ld3d11 -ldxgi -ldxguid -lmfplat -lmfreadwrite -lmfuuid -lole32 -luuid -lshell32 -luser32 -lgdi32 -ladvapi32 >> build.log 2>&1
if errorlevel 1 goto failed
echo OK: Replay.exe
pause
exit /b 0

:nogcc
echo g++ not found in PATH.
pause
exit /b 1

:oldgcc
echo This g++ is not MinGW-w64. Compiler target and version:
g++ -dumpmachine
g++ -dumpversion
echo Install w64devkit or MSYS2 and put its bin folder first in PATH.
pause
exit /b 1

:failed
type build.log
echo.
echo Build failed. Send the file build.log.
pause
exit /b 1
