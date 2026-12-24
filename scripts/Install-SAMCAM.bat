@echo off
setlocal
title SAMCAM Studio Installer
echo Installing SAMCAM Studio to "%LOCALAPPDATA%\SAMCAM"...
set "DEST=%LOCALAPPDATA%\SAMCAM"
if not exist "%DEST%" mkdir "%DEST%"
xcopy /E /I /Y "%~dp0*" "%DEST%\" >nul

powershell -NoProfile -Command "$ws = New-Object -ComObject WScript.Shell; $d = $ws.CreateShortcut([Environment]::GetFolderPath('Desktop') + '\SAMCAM Studio.lnk'); $d.TargetPath = '%DEST%\SAMCAM.exe'; $d.WorkingDirectory = '%DEST%'; $d.Save(); $s = $ws.CreateShortcut([Environment]::GetFolderPath('Programs') + '\SAMCAM Studio.lnk'); $s.TargetPath = '%DEST%\SAMCAM.exe'; $s.WorkingDirectory = '%DEST%'; $s.Save()"

echo.
echo SAMCAM Studio installed successfully!
echo Shortcuts created on Desktop and Start Menu.
echo Launching SAMCAM Studio...
start "" "%DEST%\SAMCAM.exe"
endlocal
