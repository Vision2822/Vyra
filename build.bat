@echo off
echo ==========================================
echo   Vyra Client - Build (MSYS2 MinGW64)
echo ==========================================

set PATH=C:\msys64\mingw64\bin;%PATH%

echo.
echo [1/2] Building inject.exe ...
g++ -o inject.exe src/injector.cpp -static -s -O2
if %ERRORLEVEL% NEQ 0 (
    echo [FAIL] injector
    pause
    exit /b 1
)
echo [OK] inject.exe

echo.
echo [2/2] Building overlay.dll ...
g++ -shared -o overlay.dll src/main.cpp src/java_bridge.cpp src/overlay.cpp src/gui.cpp src/esp.cpp -Iinclude -static-libgcc -static-libstdc++ -ld2d1 -ldwrite -ldwmapi -lgdi32 -luser32 -lole32 -luuid -s -O2
if %ERRORLEVEL% NEQ 0 (
    echo [FAIL] overlay.dll
    pause
    exit /b 1
)
echo [OK] overlay.dll

echo.
echo ==========================================
echo   Build OK!
echo.
echo   1. Open Lunar Client, load a world
echo   2. Run inject.exe as Administrator
echo   3. Press ` (backtick) to open/close GUI
echo   4. Press END to unload
echo ==========================================
pause