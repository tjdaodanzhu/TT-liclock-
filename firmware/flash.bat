@echo off
rem =====================================================================
rem  LiClock HW30 one-click flash (Windows)
rem  1. Edit PORT and IMG below to match your device and chosen firmware
rem  2. Double-click to run. Needs: pip install esptool
rem  IMG options (this folder):
rem    hw30_290\LiClock_hw30_290_full4MB_v2026.12.11.bin          E029A01 2.9 B/W
rem    hw30_t5_solo_bg\...full4MB...bin                           WF0290T5 / GDEW029T5
rem    hw30_290c\...full4MB...bin                                 2.9 tri-color (test)
rem    hw30_420_t91_cal\...full4MB...bin                          4.2 calendar fw
rem =====================================================================
set PORT=COM3
set IMG=hw30_290\LiClock_hw30_290_full4MB_v2026.12.11.bin

python -m esptool --chip esp32 --port %PORT% --baud 921600 write_flash 0x0 "%IMG%"
if errorlevel 1 (
  echo.
  echo [FAIL] esptool not found or wrong COM port.
  echo        Try: pip install esptool   (or use esptool.py directly)
) else (
  echo.
  echo [OK] Firmware written. Now write the data image once (first time only):
  echo      python -m esptool --chip esp32 --port %PORT% write_flash 0x310000 filesystem_v2026.12.11.bin
)
pause
