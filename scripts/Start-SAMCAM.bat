@echo off
setlocal EnableExtensions EnableDelayedExpansion
title SAMCAM Studio - Startup Diagnostics
cd /d "%~dp0"

if not exist "logs" mkdir "logs"
set "LOGFILE=%~dp0logs\startup.log"
echo === SAMCAM Startup [%date% %time%] === > "%LOGFILE%"

echo.
echo   [SAMCAM] Professional Android Webcam Studio (App-Free PC Edition)
echo   Running pre-flight checks...
echo.

set "MISSING=0"

if exist "SAMCAM.exe" (
    echo   [OK] SAMCAM.exe found
    echo [OK] SAMCAM.exe >> "%LOGFILE%"
) else (
    echo   [ERROR] SAMCAM.exe missing!
    echo [ERROR] SAMCAM.exe missing >> "%LOGFILE%"
    set "MISSING=1"
)

if exist "platform-tools\adb.exe" (
    echo   [OK] Bundled ADB platform-tools found
    echo [OK] platform-tools\adb.exe >> "%LOGFILE%"
) else (
    echo   [WARN] platform-tools\adb.exe not found
    echo [WARN] platform-tools\adb.exe not found >> "%LOGFILE%"
)

if exist "dependencies\samcam-server.jar" (
    echo   [OK] App-free ADB device server module found
    echo [OK] dependencies\samcam-server.jar >> "%LOGFILE%"
) else (
    echo   [ERROR] dependencies\samcam-server.jar missing!
    echo [ERROR] dependencies\samcam-server.jar missing >> "%LOGFILE%"
    set "MISSING=1"
)

if exist "dependencies\samcam_engine.dll" (
    echo   [OK] Native AI and Video Engine found
    echo [OK] dependencies\samcam_engine.dll >> "%LOGFILE%"
) else (
    echo   [ERROR] dependencies\samcam_engine.dll missing!
    echo [ERROR] dependencies\samcam_engine.dll missing >> "%LOGFILE%"
    set "MISSING=1"
)

if exist "drivers\samcam-vcam64.dll" (
    reg query "HKCU\SOFTWARE\Classes\CLSID\{7D8F3A1E-4C2B-4E91-9A62-8F03D4C1E201}" >nul 2>&1
    if errorlevel 1 (
        reg query "HKLM\SOFTWARE\Classes\CLSID\{7D8F3A1E-4C2B-4E91-9A62-8F03D4C1E201}" >nul 2>&1
        if errorlevel 1 (
            echo   [INIT] Registering SAMCAM Virtual Camera driver...
            regsvr32.exe /s /n /i:user "%~dp0drivers\samcam-vcam64.dll"
        )
    )
    echo   [OK] Virtual Camera driver ready
    echo [OK] drivers\samcam-vcam64.dll >> "%LOGFILE%"
) else (
    echo   [WARN] drivers\samcam-vcam64.dll missing
)

if "%MISSING%"=="1" (
    echo.
    echo   Startup failed due to missing critical files. See logs\startup.log
    pause
    exit /b 1
)

if exist "platform-tools\adb.exe" (
    echo   [INIT] Starting ADB daemon...
    "%~dp0platform-tools\adb.exe" start-server >> "%LOGFILE%" 2>&1
)

echo   [LAUNCH] Starting SAMCAM Studio...
start "" "%~dp0SAMCAM.exe"
ping -n 2 127.0.0.1 >nul
exit /b 0
