# SAMCAM Troubleshooting Guide

## 1. "No Android device detected"
- Verify the USB cable supports data transfer (not a charge-only cable).
- Ensure **Developer Options → USB Debugging** is enabled on the phone.
- Try a motherboard USB 3.0/2.0 port directly rather than an unpowered hub.
- Open **Settings → Advanced & Diagnostics → Re-Run Checks** to inspect `adb devices -l` output.

## 2. "USB Debugging Authorization Pending" (`unauthorized`)
- Unlock your phone screen and tap **Allow** on the **Allow USB debugging?** RSA dialog (check *Always allow from this computer*).
- If the prompt never appears, toggle **USB Debugging** off and back on or tap **Revoke USB debugging authorizations**.

## 3. Direct Camera2 Blocked / OEM Compatibility Message
- On Xiaomi/Redmi/POCO (HyperOS/MIUI) or Realme/OPPO/Vivo devices, check **Developer Options** and enable **USB debugging (Security settings)** if present.
- If the device ROM still restricts shell Camera2, use the **Screen Mirror Fallback** mode toggle in **Devices** and open the phone's built-in Camera app.
- If **`CAMERA_ERROR: Camera already in use`**, close the phone's stock Camera app or video-call app and click **Connect** again.

## 4. "Wireless ADB Unavailable"
- When using `Enable Wireless ADB (No App)`, note that Android resets TCP/IP ADB mode (`5555`) after a phone reboot — reconnect USB once and click **Enable Wireless ADB**, or use Android 11+ **Developer Options → Wireless debugging** IP:port pairing in **Devices**.
- Ensure both PC and phone are on the same local subnet (not Guest/AP-isolated Wi-Fi).

## 5. "SAMCAM Virtual Camera" Missing in OBS Studio
- Open **SAMCAM → Virtual Camera** and check **Driver Registration Status**.
- Click **Repair User Registration** (no admin required) or **Install System-Wide + Win11 MF Driver (UAC)** (admin).
- Completely restart **OBS Studio** after driver registration.

## 6. Video Lag, Dropped Frames, or Decoder Errors
- Use a USB 3.0 cable/port for 4K/60fps streams, or adjust bitrate to 8–12 Mbps.
- Keep **GPU Acceleration Mode** on **Auto** in **Settings → Performance** (uses NVIDIA CUDA NVDEC + DirectML GPU on RTX cards, D3D11VA on Intel/AMD, or CPU fallback).
- For 60 FPS AI background effects on lighter GPUs, set **AI Segmentation Engine** to **PC Processing (Selfie Fast)**.

## 7. Logs & Reset
- Diagnostic logs are saved under `logs\samcam.log`.
- To reset configuration, use **Settings → Reset Defaults** or remove `config\samcam.json`.
