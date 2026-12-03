@echo off
setlocal

title Serial Monitor - Fire Smart Alarm

set "PIO=%USERPROFILE%\.platformio\penv\Scripts\platformio.exe"

if not exist "%PIO%" (
    echo PlatformIO tidak ditemukan!
    pause
    exit /b 1
)

echo ==========================================
echo     SERIAL MONITOR FIRE SMART ALARM
echo ==========================================
echo ESP32_001 = COM5
echo ESP32_002 = COM4
echo.
echo Pastikan port tidak sedang digunakan.
echo.

start "ESP32 LAB 01 - COM5" cmd /k ""%PIO%" device monitor -p COM5 -b 115200"

timeout /t 2 /nobreak >nul

start "ESP32 LAB 02 - COM4" cmd /k ""%PIO%" device monitor -p COM4 -b 115200"

endlocal