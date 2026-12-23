# SAMCAM Setup, App-Free Architecture & OBS Studio Guide

## 1. One-Click Windows Startup

### Option A: Windows Installer (`SAMCAM-Setup.exe`)
1. Run `SAMCAM-Setup.exe`.
2. It installs SAMCAM Studio, creates **Desktop** and **Start Menu** shortcuts, optionally registers **Start with Windows**, and automatically registers **`SAMCAM Virtual Camera`** for OBS Studio (no Administrator prompt needed for OBS/Zoom/Discord).
3. Double-click the **SAMCAM Studio** shortcut — the main interface opens directly with no terminal window, auto-initializes ADB and Virtual Camera, and checks for connected phones.

### Option B: Portable ZIP (`SAMCAM-Portable.zip`)
1. Extract `SAMCAM-Portable.zip` anywhere (for example `C:\Tools\SAMCAM`).
2. Double-click **`SAMCAM.exe`** directly — SAMCAM self-registers `SAMCAM Virtual Camera` for your user account, starts bundled ADB silently in the background, and opens straight into SAMCAM Studio. (You can also run `Start-SAMCAM.bat` if you want pre-flight terminal diagnostics.)

### Optional: System-Wide / Windows 11 Media Foundation Driver
To also expose `SAMCAM Virtual Camera` inside sandboxed Windows Store / UWP apps (such as the Windows Camera app):
- Open **SAMCAM → Virtual Camera** and click **Install System-Wide + Win11 MF Driver (UAC)**, or run `drivers\install-mf-virtualcam.bat` as Administrator.

---

## 2. One-Time Phone Preparation (No App Installation Required)

You do **not** install, configure, or open any app on your Android phone:
1. On your Android phone, open **Settings → About Phone** and tap **Build Number** 7 times to unlock **Developer Options**.
2. Open **Settings → System → Developer Options** and enable **USB Debugging**.
3. Plug the phone into your PC using a USB data cable.
4. When your phone shows **Allow USB debugging?**, check **Always allow from this computer** and tap **Allow**.

From then on, whenever you plug your phone into Windows and open **SAMCAM Studio**, camera streaming starts automatically.

---

## 3. Phone Usability & Android Limitations (Honest Technical Notes)

- **Normal Phone Use While Streaming**: In **Direct Camera2 Mode**, SAMCAM captures directly from the Android camera HAL via ADB shell (`com.android.shell`) without displaying anything on your phone screen or locking your phone. You can use other apps or lock/turn off the screen on tested Android 12–16 devices such as Motorola Edge 50 Fusion.
- **Exclusive Hardware Camera Access**: Android grants camera sensor streams cleanly in background, **unless** another camera app (Stock Camera, Snapchat, WhatsApp Video, etc.) opens the same camera lens at the same time. Closing the competing app resumes normal capture.
- **OEM Security Variations**: Some manufacturer ROMs (certain aggressive Xiaomi/OPPO/Realme/Vivo builds) require enabling **USB debugging (Security settings)** in Developer Options or block shell `Camera2` capture at the SELinux/framework level. When Direct Camera2 is blocked by a ROM, SAMCAM reports the exact compatibility status and automatically switches to **App-Free Screen Mirror Fallback** (`VirtualDisplay` capture).
- **Wireless ADB Notice**: Enabling Wireless ADB via `adb tcpip 5555` persists until the phone reboots. Android 11+ **Developer Options → Wireless debugging** works purely wirelessly without ever connecting a USB cable, using the **Devices → Wireless ADB** pairing panel.

---

## 4. App-Free Wireless Streaming (Wi-Fi)

1. While connected via USB, open **Devices** in SAMCAM Studio and click **Enable Wireless ADB (No App)** (or enter your phone's **Developer Options → Wireless debugging** IP:port).
2. Unplug the USB cable — Smart Connect automatically fails over to Wireless ADB, and seamlessly upgrades back to USB whenever the cable is reconnected.

---

## 5. Using SAMCAM in OBS Studio

1. Confirm **`OBS VCAM LIVE`** appears in the top right of SAMCAM Studio.
2. Open **OBS Studio** → **Sources** → **+** → **Video Capture Device**.
3. Choose **`SAMCAM Virtual Camera`**.
4. Recommended settings:
   - Resolution/FPS Type: **Custom**
   - Resolution: **1920x1080** (or **1280x720** / **2560x1440** / **3840x2160**)
   - FPS: **Match Output FPS** (`30` / `60`)
   - Video Format: **NV12**
5. PC-side DirectML background blur, custom background replacement, auto-framing, and color adjustments stream directly into OBS Studio even when SAMCAM Studio is minimized to the system tray.
