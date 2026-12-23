@echo off
cd /d "%~dp0.."
if not exist "platform-tools\adb.exe" (
    echo [ERROR] platform-tools\adb.exe not found!
    pause
    exit /b 1
)
echo Waiting for USB-connected Android device...
platform-tools\adb.exe wait-for-device
echo Installing SAMCAM Companion APK...
platform-tools\adb.exe install -r "%~dp0SAMCAM-Companion.apk"
platform-tools\adb.exe shell pm grant com.samcam.companion android.permission.CAMERA >nul 2>&1
platform-tools\adb.exe shell pm grant com.samcam.companion android.permission.RECORD_AUDIO >nul 2>&1
platform-tools\adb.exe shell pm grant com.samcam.companion android.permission.POST_NOTIFICATIONS >nul 2>&1
platform-tools\adb.exe shell am start -n com.samcam.companion/.MainActivity
echo Done!
pause
