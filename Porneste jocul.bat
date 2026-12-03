@echo off
rem Porneste serverul (intr-o fereastra separata) si fereastra jocului pentru tine.
rem Irina (sau oricine din aceeasi retea) porneste doar "Joaca Kingdoms in Ruins.bat" din zip.
cd /d "%~dp0"
where py >nul 2>nul
if %errorlevel%==0 (
    start "Kingdoms in Ruins - SERVER (nu inchide fereastra asta)" /D "%~dp0server" cmd /k py server.py
) else (
    start "Kingdoms in Ruins - SERVER (nu inchide fereastra asta)" /D "%~dp0server" cmd /k python server.py
)
timeout /t 2 /nobreak >nul
start "" "%~dp0windows-client\KingdomsInRuins\bin\KingdomsInRuins.exe"
