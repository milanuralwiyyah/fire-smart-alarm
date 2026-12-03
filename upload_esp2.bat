
@echo off
title Upload Cek MAC ESP32_002

set "PIO=%USERPROFILE%\.platformio\penv\Scripts\platformio.exe"
set "PROJECT=%~dp0"

cd /d "%PROJECT%"

echo =====================================
echo       UPLOAD CEK MAC ESP32_002
echo       PORT: COM4
echo =====================================
echo.

"%PIO%" run -e esp32_002 -t upload

echo.
echo Upload selesai.
pause