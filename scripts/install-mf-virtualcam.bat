@echo off
cd /d "%~dp0"
net session >nul 2>&1
if not %errorlevel%==0 (
    echo Requesting Administrator privileges to register Windows 11 Media Foundation Virtual Camera...
    powershell -NoProfile -Command "Start-Process '%~f0' -Verb RunAs"
    exit /b 0
)
echo Registering SAMCAM System-Wide DirectShow and Windows 11 Media Foundation Virtual Camera...
regsvr32.exe /s "%~dp0samcam-vcam64.dll"
if exist "%~dp0samcam-vcam32.dll" regsvr32.exe /s "%~dp0samcam-vcam32.dll"
if exist "%~dp0samcam-mfcam64.dll" regsvr32.exe /s "%~dp0samcam-mfcam64.dll"
echo Registration complete!
pause
