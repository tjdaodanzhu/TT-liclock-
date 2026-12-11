@echo off
rem LiClock PC monitor sender. Double-click to run.
rem Autostart: Win+R -> shell:startup -> put shortcut of this file there.
cd /d "%~dp0"
python pc_monitor.py
pause
