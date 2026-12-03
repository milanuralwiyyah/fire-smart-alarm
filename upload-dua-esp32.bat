@echo off
setlocal
title Upload Fire Smart Alarm - 2 ESP32

set "PIO=%USERPROFILE%\.platformio\penv\Scripts\platformio.exe"
set "PROJECT=%~dp0"

if not exist "%PIO%" (
    echo PlatformIO tidak ditemukan!
    pause
    exit /b 1
)

cd /d "%PROJECT%"

echo ==========================================
echo     FIRE SMART ALARM - DUA ESP32
echo ==========================================
echo ESP32_001 = COM5
echo ESP32_002 = COM4
echo.
echo Pastikan Serial Monitor sudah ditutup.
echo.
pause

echo.
echo [1/2] Upload ESP32_001 ke COM5...
"%PIO%" run -e esp32_001 -t upload

if errorlevel 1 (
    echo.
    echo Upload ESP32_001 GAGAL!
    pause
    exit /b 1
)

echo.
echo [2/2] Upload ESP32_002 ke COM4...
"%PIO%" run -e esp32_002 -t upload

if errorlevel 1 (
    echo.
    echo Upload ESP32_002 GAGAL!
    pause
    exit /b 1
)

echo.
echo ==========================================
echo KEDUA ESP32 BERHASIL DI-UPLOAD!
echo ==========================================
pause
endlocal