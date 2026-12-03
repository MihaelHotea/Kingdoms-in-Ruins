@echo off
rem Starts the Kingdoms in Ruins server. Double-click it, or run it from a terminal.
cd /d "%~dp0"
where py >nul 2>nul
if %errorlevel%==0 (
    py server.py
) else (
    python server.py
)
pause
