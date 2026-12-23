# SAMCAM — Professional Android Webcam Studio for Windows (PC-Only Edition)

SAMCAM turns any compatible Android smartphone into a professional, low-latency, GPU-accelerated webcam for OBS Studio, Zoom, Discord, Microsoft Teams, and streaming workflows on Windows 11/10 — **without installing or opening any companion Android app**.

## Key Capabilities

- **100% App-Free Android Camera Access**:
  - **Direct Camera2 Mode (Primary)**: Uses bundled ADB and an ephemeral shell-level capture module (`samcam-server.jar` executed over `app_process` under `com.android.shell`, never installed as an APK) to access your phone's front, rear wide, ultra-wide, and telephoto cameras directly. Your phone screen stays completely free for normal use.
  - **App-Free Screen Mirror Fallback**: On customized OEM ROMs that restrict shell `Camera2` access, SAMCAM automatically falls back to an app-free `VirtualDisplay` / `SurfaceControl` screen mirror so streaming still works cleanly without installing an APK.
- **Universal Device Detection**: Automatically inspects connected Android devices (`manufacturer`, `model`, Android version, USB debugging/RSA authorization, sensor capabilities) and reports compatibility honestly across Samsung, Motorola, Google Pixel, OnePlus, Xiaomi, and other Android devices.
- **USB & Wireless ADB Transport**: Zero-configuration USB streaming plus optional app-free Wireless ADB (`adb tcpip 5555` or Android 11+ Wireless Debugging) with Smart Connect priority (`USB → Saved Wireless ADB`) and automatic reconnection.
- **All Camera Controls on PC**: Dynamically exposes hardware-supported resolutions (up to 4K), FPS (24/25/30/50/60), H.264/HEVC encoding, zoom, exposure (Auto/Manual ISO, Shutter, EV, AE Lock), focus (CAF/Single AF/Manual Diopters + Tap-to-Focus + Focus Peaking), White Balance (presets + Kelvin), Torch, HDR, and OIS/EIS stabilization.
- **PC-Side GPU AI Background Effects**:
  - Real-time portrait alpha matting and face tracking entirely on your Windows GPU via **ONNX Runtime DirectML** (`MODNet` portrait matting + `MediaPipe Selfie Segmentation` + `YuNet` face tracking), with CPU fallback.
  - Portrait Bokeh Blur, Custom Image/Video Background, Virtual Green Screen, Solid Color, Transparent Removal, Background Dimming, and Auto-Framing with headroom control.
- **Genuine Windows Virtual Camera & OBS Integration**:
  - Registers **`SAMCAM Virtual Camera`** automatically as a native DirectShow capture device (`NV12`, `YUY2`, `RGB32`, 480p–4K, 30/60 FPS) inside **OBS Studio → Sources → Add → Video Capture Device**.
  - Optional Windows 11 Media Foundation (`MFCreateVirtualCamera`) driver included in `drivers/`.
- **Local MP4 Recording & Snapshots**: Hardware-accelerated `NVENC` / `MediaFoundation` / `x264` MP4 recording, pause/resume, AAC microphone capture, and instant PNG screenshots.

## Folder Structure (Portable Release / Installed Folder)

- `SAMCAM.exe` — Primary 1-click Windows Desktop Studio application (no terminal window required)
- `Start-SAMCAM.bat` — Optional diagnostic console launcher (exits automatically once launched)
- `platform-tools/` & `adb/` — Bundled Android Debug Bridge (`adb.exe`)
- `dependencies/` — `samcam-server.jar` (ephemeral ADB shell module, no APK), `samcam_engine.dll`, FFmpeg libraries, ONNX Runtime DirectML, and `.onnx` AI models
- `drivers/` — `samcam-vcam64.dll`, `samcam-vcam32.dll`, `samcam-mfcam64.dll`, and registration scripts
- `config/` — User settings (`samcam.json`), effect presets, and remembered device list
- `logs/` — Startup and runtime diagnostic logs
- `LICENSES/` — Open-source component licenses and attributions

## Quick Start

1. Double-click **`SAMCAM.exe`** (or the **SAMCAM Studio** Desktop / Start Menu shortcut). No terminal window opens.
2. Connect your Android phone via USB with **USB Debugging** enabled (tap **Allow** once on the phone's RSA prompt).
3. SAMCAM automatically detects your phone, initializes the camera with zero app installation, and displays your live feed.
4. In **OBS Studio**, add a **Video Capture Device** source and choose **`SAMCAM Virtual Camera`**.

See [SETUP.md](SETUP.md) for setup details, Wireless ADB, and Android compatibility notes, and [TROUBLESHOOTING.md](TROUBLESHOOTING.md) for diagnostic steps.
