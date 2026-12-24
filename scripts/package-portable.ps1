$ErrorActionPreference = "Stop"

$Root = "c:\Users\samay\OneDrive\Desktop\samcam"
$Dist = Join-Path $Root "dist"
$Pkg = Join-Path $Dist "SAMCAM"

Write-Host "[SAMCAM] Packaging zero-APK portable distribution into $Pkg..."
if (Test-Path $Pkg) {
    Get-ChildItem $Pkg -Recurse -Force | ForEach-Object {
        if (-not $_.PSIsContainer) {
            Remove-Item $_.FullName -Force -ErrorAction SilentlyContinue
        }
    }
}
# Remove legacy android companion folder inside dist\SAMCAM if left over from earlier builds
$LegacyApkDir = Join-Path $Pkg "android"
if (Test-Path $LegacyApkDir) {
    Remove-Item -Recurse -Force $LegacyApkDir -ErrorAction SilentlyContinue
}

New-Item -ItemType Directory -Force -Path `
    $Pkg, `
    "$Pkg\platform-tools", `
    "$Pkg\adb", `
    "$Pkg\dependencies\models", `
    "$Pkg\drivers", `
    "$Pkg\config", `
    "$Pkg\logs", `
    "$Pkg\LICENSES" | Out-Null

# 1. Windows Executable + Optional Preflight Launcher
$ExeSrc = Join-Path $Root "desktop\src-tauri\target\release\samcam.exe"
if (-not (Test-Path $ExeSrc)) { throw "Missing release binary: $ExeSrc" }
Copy-Item $ExeSrc "$Pkg\SAMCAM.exe" -Force
Copy-Item "$Root\scripts\Start-SAMCAM.bat" "$Pkg\Start-SAMCAM.bat" -Force

# 2. Bundled ADB Platform-Tools (both platform-tools/ and adb/ per layout spec)
$PtSrc = "$Root\.toolchain\extracted-pt\platform-tools"
if (-not (Test-Path "$PtSrc\adb.exe")) { $PtSrc = "$Root\.toolchain\android-sdk\platform-tools" }
Copy-Item "$PtSrc\adb.exe", "$PtSrc\AdbWinApi.dll", "$PtSrc\AdbWinUsbApi.dll" "$Pkg\platform-tools\" -Force
Copy-Item "$PtSrc\adb.exe", "$PtSrc\AdbWinApi.dll", "$PtSrc\AdbWinUsbApi.dll" "$Pkg\adb\" -Force
if (Test-Path "$PtSrc\NOTICE.txt") { Copy-Item "$PtSrc\NOTICE.txt" "$Pkg\LICENSES\ADB-PLATFORM-TOOLS-NOTICE.txt" -Force }

# 3. Dependencies (app-free samcam-server.jar, samcam_engine.dll, FFmpeg, ONNX Runtime DirectML, AI Models)
$ServerJarSrc = "$Root\android-server\build\samcam-server.jar"
if (-not (Test-Path $ServerJarSrc)) {
    & powershell -ExecutionPolicy Bypass -File "$Root\android-server\build-server.ps1"
}
if (-not (Test-Path $ServerJarSrc)) { throw "Missing samcam-server.jar!" }
Copy-Item $ServerJarSrc "$Pkg\dependencies\samcam-server.jar" -Force

Copy-Item "$Root\native-ai\build\*.dll" "$Pkg\dependencies\" -Force
$FfRoot = (Get-ChildItem "$Root\.toolchain\ffmpeg-shared" -Directory | Select-Object -First 1).FullName
Copy-Item "$FfRoot\bin\ffmpeg.exe", "$FfRoot\bin\ffprobe.exe" "$Pkg\dependencies\" -Force
Copy-Item "$FfRoot\LICENSE.txt" "$Pkg\LICENSES\FFMPEG-LICENSE.txt" -Force
Copy-Item "$Root\.toolchain\models\*.onnx" "$Pkg\dependencies\models\" -Force

# 4. Virtual Camera Drivers & Registration Scripts
Get-ChildItem "$Pkg\drivers" -Filter "*.old*" -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
foreach ($drv in @("samcam-vcam64.dll", "samcam-vcam32.dll", "samcam-mfcam64.dll")) {
    $src = Join-Path "$Root\native-vcam\build" $drv
    $dst = Join-Path "$Pkg\drivers" $drv
    try {
        Copy-Item $src $dst -Force -ErrorAction Stop
    } catch {
        # Locked on disk by a running consumer: rename locked image to .old so the new DLL path is ready on next load
        $old = "$dst.old.$([DateTimeOffset]::UtcNow.ToUnixTimeSeconds())"
        try {
            if (Test-Path $dst) { Move-Item -Force $dst $old -ErrorAction Stop }
            Copy-Item $src $dst -Force -ErrorAction Stop
            Write-Host "Replaced in-use driver DLL ($drv); restart consuming apps to load update."
        } catch {
            Write-Warning "Skipping in-use driver DLL ($drv): $($_.Exception.Message)"
        }
    }
}
Copy-Item "$Root\scripts\register-vcam.bat", `
          "$Root\scripts\unregister-vcam.bat", `
          "$Root\scripts\install-mf-virtualcam.bat" "$Pkg\drivers\" -Force

# 5. Documentation & Licenses
Copy-Item "$Root\README.md", "$Root\SETUP.md", "$Root\TROUBLESHOOTING.md" "$Pkg\" -Force
Copy-Item "$Root\LICENSES\*" "$Pkg\LICENSES\" -Force
Copy-Item "$Root\.toolchain\models\*-LICENSE.txt" "$Pkg\LICENSES\" -Force

# 6. Default Config (UTF-8 without BOM)
$defCfgJson = @'
{
  "startWithWindows": false,
  "minimizeToTray": true,
  "theme": "obsidian",
  "language": "en",
  "autoStartStream": true,
  "smartConnect": true,
  "preferUsb": true,
  "autoReconnect": true,
  "autoUpgradeToUsb": true,
  "gpuMode": "auto",
  "previewQuality": "high",
  "defaultResolution": "1920x1080",
  "defaultFps": 30,
  "defaultBitrateKbps": 10000,
  "defaultCodec": "h264",
  "qualityPreset": "high",
  "recordingDir": "",
  "screenshotDir": "",
  "autoCleanupDays": 0,
  "audioEnabled": false,
  "echoReduction": true,
  "noiseSuppression": true
}
'@
[System.IO.File]::WriteAllText("$Pkg\config\samcam.default.json", $defCfgJson, (New-Object System.Text.UTF8Encoding($false)))
Copy-Item "$Root\scripts\Install-SAMCAM.bat" "$Pkg\Install-SAMCAM.bat" -Force

# 7. Create Portable ZIP cleanly (excluding any locked .old.* driver rename artifacts)
$ZipOut = Join-Path $Dist "SAMCAM-Portable.zip"
if (Test-Path $ZipOut) { Remove-Item -Force $ZipOut }
$OldFiles = Get-ChildItem $Pkg -Recurse -Filter "*.old.*" -ErrorAction SilentlyContinue
if ($OldFiles) {
    $StageZip = Join-Path $Dist "_stage_zip\SAMCAM"
    if (Test-Path "$Dist\_stage_zip") { Remove-Item -Recurse -Force "$Dist\_stage_zip" }
    New-Item -ItemType Directory -Force -Path $StageZip | Out-Null
    & robocopy $Pkg $StageZip /E /XF "*.old.*" /NFL /NDL /NJH /NJS /NC /NS | Out-Null
    Compress-Archive -Path $StageZip -DestinationPath $ZipOut -CompressionLevel Optimal
    Remove-Item -Recurse -Force "$Dist\_stage_zip"
} else {
    Compress-Archive -Path $Pkg -DestinationPath $ZipOut -CompressionLevel Optimal
}

Write-Host "[SAMCAM] Zero-APK Portable package ready:"
Write-Host "  Folder: $Pkg"
Write-Host "  ZIP:    $ZipOut ($([math]::Round((Get-Item $ZipOut).Length / 1MB, 1)) MB)"
