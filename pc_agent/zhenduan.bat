@echo off
rem Two-way UDP probe. Run while PC is on the clock's WiFi (192.168.3.x).
rem Needs the DIAG firmware flashed first. Result -> diagnose_result.txt
cd /d "%~dp0"
python diagnose_pc.py
pause
