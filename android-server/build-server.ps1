param(
    [switch]$SkipCopy
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$ServerDir = $PSScriptRoot
$Toolchain = Join-Path $Root ".toolchain"
$SdkDir = Join-Path $Toolchain "android-sdk"
$AndroidJar = Join-Path $SdkDir "platforms\android-35\android.jar"
$D8Bat = Join-Path $SdkDir "build-tools\35.0.0\d8.bat"

$JdkDir = (Get-ChildItem "C:\Program Files\Eclipse Adoptium" -Directory | Select-Object -First 1).FullName
if (-not $JdkDir) { throw "JDK not found under C:\Program Files\Eclipse Adoptium" }
$env:JAVA_HOME = $JdkDir
$env:PATH = "$JdkDir\bin;$env:PATH"

$BuildDir = Join-Path $ServerDir "build"
$StubOut = Join-Path $BuildDir "stubs-out"
$ClsOut = Join-Path $BuildDir "classes-out"
$ClassesJar = Join-Path $BuildDir "classes.jar"
$OutJar = Join-Path $BuildDir "samcam-server.jar"

if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
New-Item -ItemType Directory -Force -Path $StubOut, $ClsOut | Out-Null

# 1. Compile compile-only stubs (never packaged into DEX)
$StubSources = Get-ChildItem -Recurse (Join-Path $ServerDir "stubs") -Filter "*.java" | ForEach-Object { $_.FullName }
& "$JdkDir\bin\javac.exe" --release 11 -cp $AndroidJar -d $StubOut $StubSources
if ($LASTEXITCODE -ne 0) { throw "Stub compilation failed" }

# 2. Compile SamcamServer Java sources
$AppSources = Get-ChildItem -Recurse (Join-Path $ServerDir "src") -Filter "*.java" | ForEach-Object { $_.FullName }
& "$JdkDir\bin\javac.exe" --release 11 -cp "$StubOut;$AndroidJar" -d $ClsOut $AppSources
if ($LASTEXITCODE -ne 0) { throw "Server compilation failed" }

# 3. Package .class files and convert to Android DEX jar via d8
& "$JdkDir\bin\jar.exe" cf $ClassesJar -C $ClsOut .
if ($LASTEXITCODE -ne 0) { throw "jar packaging failed" }

& $D8Bat --min-api 26 --output $OutJar $ClassesJar
if ($LASTEXITCODE -ne 0) { throw "d8 conversion failed" }

if (-not $SkipCopy) {
    $DepsDir = Join-Path $Root "desktop\src-tauri\resources"
    New-Item -ItemType Directory -Force -Path $DepsDir | Out-Null
    Copy-Item -Force $OutJar (Join-Path $DepsDir "samcam-server.jar")
}

Write-Host "Built app-free device server: $OutJar ($((Get-Item $OutJar).Length) bytes)"
