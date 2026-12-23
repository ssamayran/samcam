@echo off
cd /d "%~dp0"
echo Registering SAMCAM Virtual Camera (64-bit DirectShow)...
net session >nul 2>&1
if %errorlevel%==0 (
    regsvr32.exe /s "%~dp0samcam-vcam64.dll"
    if exist "%~dp0samcam-vcam32.dll" regsvr32.exe /s "%~dp0samcam-vcam32.dll"
    echo Registered system-wide (HKLM).
) else (
    regsvr32.exe /s /n /i:user "%~dp0samcam-vcam64.dll"
    echo Registered for current user (HKCU - no admin needed).
)
echo Done. Restart OBS Studio to refresh Video Capture Devices.
pause
