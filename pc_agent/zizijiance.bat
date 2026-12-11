@echo off
rem PC monitor OFFLINE self-test. Run this while PC is connected to the clock's WiFi (192.168.3.x).
rem Result written to offline_test_result.txt in this folder.
cd /d "%~dp0"
python offline_test.py
pause
