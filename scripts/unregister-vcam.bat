@echo off
cd /d "%~dp0"
echo Unregistering SAMCAM Virtual Camera...
regsvr32.exe /u /s /n /i:user "%~dp0samcam-vcam64.dll"
net session >nul 2>&1
if %errorlevel%==0 (
    regsvr32.exe /u /s "%~dp0samcam-vcam64.dll"
    if exist "%~dp0samcam-vcam32.dll" regsvr32.exe /u /s "%~dp0samcam-vcam32.dll"
    if exist "%~dp0samcam-mfcam64.dll" regsvr32.exe /u /s "%~dp0samcam-mfcam64.dll"
)
echo Unregistered cleanly.
pause
