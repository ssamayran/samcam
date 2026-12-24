package com.samcam.server;

import android.content.Context;
import android.net.LocalServerSocket;
import android.net.LocalSocket;
import android.os.BatteryManager;
import android.os.Build;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * App-free Android device camera server executed via ADB app_process as UID 2000 (com.android.shell).
 * Zero APK installation or companion Android UI required.
 */
public final class SamcamServer {
    private final Context context;
    private final String deviceId;
    private final int tcpPort;
    private final AtomicBoolean running = new AtomicBoolean(true);

    private CameraEngine cameraEngine;
    private ScreenMirrorFallback mirrorFallback;
    private AudioEngine audioEngine;

    private volatile DataOutputStream activeOut;
    private volatile CloseableSession activeSession;
    private volatile String activeAccessMode = "direct_camera"; // "direct_camera" | "screen_mirror" | "unsupported"
    private volatile String compatibilityNote = "Direct Camera2 hardware access ready (zero-APK shell mode)";

    private interface CloseableSession {
        void close();
    }

    public SamcamServer(Context context, String deviceId, int tcpPort) {
        this.context = context;
        this.deviceId = deviceId;
        this.tcpPort = tcpPort;
    }

    public static void main(String[] args) {
        int port = WireCodec.DEFAULT_TCP_PORT;
        String devId = null;
        for (int i = 0; i < args.length; i++) {
            if ("--port".equals(args[i]) && i + 1 < args.length) {
                port = Integer.parseInt(args[++i]);
            } else if ("--device-id".equals(args[i]) && i + 1 < args.length) {
                devId = args[++i];
            }
        }
        try {
            Context ctx = ShellContextHelper.initShellContext();
            if (devId == null || devId.isEmpty()) {
                devId = ShellContextHelper.getSystemProperty("ro.serialno", Build.MODEL.replace(' ', '_'));
            }
            System.out.println("SAMCAM_SERVER_STARTING sdk=" + Build.VERSION.SDK_INT + " model=" + Build.MODEL + " port=" + port);
            SamcamServer server = new SamcamServer(ctx, devId, port);
            server.run();
        } catch (Throwable t) {
            System.err.println("SAMCAM_SERVER_FATAL: " + t.getMessage());
            t.printStackTrace(System.err);
            System.exit(1);
        }
    }

    private void run() {
        CameraEngine.VideoCallback videoCb = (ptsUs, isKey, isHevc, data) -> {
            DataOutputStream out = activeOut;
            if (out == null) return;
            try {
                int w = cameraEngine != null ? cameraEngine.state.width : 1280;
                int h = cameraEngine != null ? cameraEngine.state.height : 720;
                WireCodec.writeVideoPacket(out, ptsUs, isKey, isHevc, w, h, data);
            } catch (Throwable ignored) {}
        };

        CameraEngine.ErrorCallback errorCb = (code, message) -> {
            sendTelemetryError(code, message);
            System.err.println("SAMCAM_ERR " + code + ": " + message);
        };

        this.cameraEngine = new CameraEngine(context, videoCb, errorCb);
        this.mirrorFallback = new ScreenMirrorFallback(context, videoCb, errorCb);
        this.audioEngine = new AudioEngine((ptsUs, sr, ch, pcm, len) -> {
            DataOutputStream out = activeOut;
            if (out == null) return;
            try {
                WireCodec.writeAudioPacket(out, ptsUs, sr, ch, pcm, len);
            } catch (Throwable ignored) {}
        });

        // Thread 1: ADB localabstract socket (bind immediately for fast host connect)
        Thread localThread = new Thread(this::acceptLocalAbstractLoop, "SamcamLocalAccept");
        localThread.start();

        // Thread 2: Optional TCP server socket (27183)
        Thread tcpThread = new Thread(this::acceptTcpLoop, "SamcamTcpAccept");
        tcpThread.start();

        // Warm camera inspection cache in background
        new Thread(() -> {
            List<CameraCapability> initialCaps = cameraEngine.inspectAllCameras();
            if (initialCaps.isEmpty()) {
                activeAccessMode = "screen_mirror";
                compatibilityNote = "Direct Camera2 enumeration returned no lenses under shell UID; Screen Mirror fallback available.";
            }
            System.out.println("SAMCAM_SERVER_READY cameras=" + initialCaps.size() + " mode=" + activeAccessMode);
        }, "SamcamWarmup").start();

        // Thread 3: Telemetry push every 2 seconds while connected
        Thread telemetryThread = new Thread(() -> {
            while (running.get()) {
                try {
                    Thread.sleep(2000);
                    if (activeOut != null) sendTelemetry();
                } catch (InterruptedException ie) {
                    break;
                } catch (Throwable ignored) {}
            }
        }, "SamcamTelemetry");
        telemetryThread.start();

        try {
            localThread.join();
        } catch (InterruptedException ignored) {}
    }

    private void acceptLocalAbstractLoop() {
        try (LocalServerSocket lss = new LocalServerSocket(WireCodec.LOCAL_ABSTRACT_SOCKET)) {
            while (running.get()) {
                final LocalSocket sock = lss.accept();
                try { sock.setSendBufferSize(65536); } catch (Throwable ignored) {}
                new Thread(() -> handleClient(
                    unwrapStream(sock, true),
                    unwrapStreamOut(sock),
                    "USB",
                    () -> { try { sock.close(); } catch (Throwable ignored) {} }
                ), "SamcamClientLocal").start();
            }
        } catch (Throwable t) {
            System.err.println("LocalServerSocket loop ended: " + t.getMessage());
        }
    }

    private static InputStream unwrapStream(LocalSocket sock, boolean dummy) {
        try { return sock.getInputStream(); } catch (Throwable t) { return null; }
    }

    private static OutputStream unwrapStreamOut(LocalSocket sock) {
        try { return sock.getOutputStream(); } catch (Throwable t) { return null; }
    }

    private void acceptTcpLoop() {
        try (ServerSocket ss = new ServerSocket()) {
            ss.setReuseAddress(true);
            ss.bind(new InetSocketAddress(tcpPort));
            while (running.get()) {
                final Socket sock = ss.accept();
                try { sock.setTcpNoDelay(true); } catch (Throwable ignored) {}
                final String mode = sock.getInetAddress() != null && sock.getInetAddress().isLoopbackAddress() ? "USB" : "Wi-Fi";
                new Thread(() -> {
                    try {
                        handleClient(
                            sock.getInputStream(),
                            sock.getOutputStream(),
                            mode,
                            () -> { try { sock.close(); } catch (Throwable ignored) {} }
                        );
                    } catch (Throwable ignored) {
                        try { sock.close(); } catch (Throwable ignored2) {}
                    }
                }, "SamcamClientTcp").start();
            }
        } catch (Throwable t) {
            System.err.println("TcpServer loop note: " + t.getMessage());
        }
    }

    private synchronized void replaceActiveSession(CloseableSession next, DataOutputStream out) {
        closeActiveClientLocked();
        activeSession = next;
        activeOut = out;
    }

    private synchronized void closeActiveClientLocked() {
        if (cameraEngine != null) cameraEngine.stopStream();
        if (mirrorFallback != null) mirrorFallback.stop();
        if (audioEngine != null) audioEngine.stop();
        activeOut = null;
        if (activeSession != null) {
            try { activeSession.close(); } catch (Throwable ignored) {}
            activeSession = null;
        }
    }

    private void handleClient(InputStream rawIn, OutputStream rawOut, String mode, CloseableSession closer) {
        try {
            DataInputStream in = new DataInputStream(new BufferedInputStream(rawIn, 32768));
            DataOutputStream out = new DataOutputStream(new BufferedOutputStream(rawOut, 16384));
            WireCodec.Packet first = WireCodec.readPacket(in);
            if (first.type != WireCodec.HANDSHAKE_REQ) {
                closer.close();
                return;
            }

            replaceActiveSession(closer, out);

            List<CameraCapability> caps = cameraEngine != null ? cameraEngine.inspectAllCameras() : Collections.emptyList();
            if (caps.isEmpty()) {
                activeAccessMode = "screen_mirror";
                compatibilityNote = "Direct Camera2 blocked or unavailable on this Android build; app-free Screen Mirror fallback active.";
            } else {
                activeAccessMode = "direct_camera";
                compatibilityNote = "Direct Camera2 hardware access ready (no Android app installed).";
            }

            JSONObject resp = new JSONObject();
            resp.put("accepted", true);
            resp.put("reason", "OK");
            resp.put("deviceId", deviceId);
            resp.put("deviceName", Build.MODEL);
            resp.put("manufacturer", Build.MANUFACTURER);
            resp.put("model", Build.MODEL);
            resp.put("androidVersion", Build.VERSION.RELEASE);
            resp.put("sdkInt", Build.VERSION.SDK_INT);
            resp.put("connectionMode", mode);
            resp.put("accessMode", activeAccessMode);
            resp.put("compatibilityNote", compatibilityNote);
            resp.put("batteryPct", getBatteryPct());
            JSONArray camArr = new JSONArray();
            for (CameraCapability c : caps) camArr.put(c.toJson());
            resp.put("cameras", camArr);

            WireCodec.writePacket(out, WireCodec.HANDSHAKE_RESP, 0L, resp.toString().getBytes(StandardCharsets.UTF_8));

            while (running.get() && activeOut == out) {
                WireCodec.Packet pkt = WireCodec.readPacket(in);
                if (pkt.type == WireCodec.PING) {
                    WireCodec.writePacket(out, WireCodec.PONG, pkt.ptsUs, pkt.payload);
                } else if (pkt.type == WireCodec.CONTROL_CMD) {
                    JSONObject cmd = new JSONObject(new String(pkt.payload, StandardCharsets.UTF_8));
                    handleControlCommand(cmd);
                }
            }
        } catch (Throwable ignored) {
        } finally {
            synchronized (this) {
                if (activeSession == closer) {
                    closeActiveClientLocked();
                } else {
                    closer.close();
                }
            }
        }
    }

    private void handleControlCommand(JSONObject cmd) {
        String action = cmd.optString("cmd", "");
        if ("start_stream".equals(action)) {
            String camId = cmd.optString("cameraId", cameraEngine.state.cameraId);
            int w = cmd.optInt("width", 1920);
            int h = cmd.optInt("height", 1080);
            int fps = cmd.optInt("fps", 30);
            int br = cmd.optInt("bitrateKbps", 8000);
            boolean hevc = cmd.optBoolean("useHevc", false);
            boolean audioOn = cmd.optBoolean("audioEnabled", false);
            boolean ns = cmd.optBoolean("noiseSuppression", true);
            boolean aec = cmd.optBoolean("echoCancel", true);
            String requestedMode = cmd.optString("accessMode", "auto");

            cameraEngine.state.width = w;
            cameraEngine.state.height = h;
            cameraEngine.state.fps = fps;
            cameraEngine.state.bitrateKbps = br;
            cameraEngine.state.useHevc = hevc;

            boolean started = false;
            if (!"screen_mirror".equals(requestedMode)) {
                started = cameraEngine.startStream(camId, w, h, fps);
                if (started) {
                    activeAccessMode = "direct_camera";
                    compatibilityNote = "Direct Camera2 streaming (phone screen remains freely usable).";
                }
            }
            if (!started) {
                boolean mir = mirrorFallback.start(w, h, fps, br, hevc);
                if (mir) {
                    activeAccessMode = "screen_mirror";
                    compatibilityNote = "App-free Screen Mirror fallback active (Direct Camera2 unavailable on this device).";
                } else {
                    activeAccessMode = "unsupported";
                    compatibilityNote = "Neither Direct Camera2 nor Screen Mirror could be initialized on this ROM.";
                }
            }
            if (audioOn) audioEngine.start(ns, aec);
            else audioEngine.stop();
            sendTelemetry();
        } else if ("stop_stream".equals(action)) {
            cameraEngine.stopStream();
            mirrorFallback.stop();
            audioEngine.stop();
        } else if ("set_audio".equals(action)) {
            boolean en = cmd.optBoolean("enabled", false);
            boolean muted = cmd.optBoolean("muted", false);
            boolean ns = cmd.optBoolean("noiseSuppression", true);
            boolean aec = cmd.optBoolean("echoCancel", true);
            if (en) {
                audioEngine.start(ns, aec);
                audioEngine.muted = muted;
            } else {
                audioEngine.stop();
            }
        } else if ("set_access_mode".equals(action)) {
            String mode = cmd.optString("accessMode", "direct_camera");
            if ("screen_mirror".equals(mode)) {
                cameraEngine.stopStream();
                boolean ok = mirrorFallback.start(
                    cameraEngine.state.width, cameraEngine.state.height,
                    cameraEngine.state.fps, cameraEngine.state.bitrateKbps, cameraEngine.state.useHevc
                );
                activeAccessMode = ok ? "screen_mirror" : "unsupported";
                compatibilityNote = ok
                    ? "Switched to app-free Screen Mirror fallback."
                    : "Screen Mirror unavailable on this device.";
            } else {
                mirrorFallback.stop();
                boolean ok = cameraEngine.startStream(
                    cameraEngine.state.cameraId, cameraEngine.state.width,
                    cameraEngine.state.height, cameraEngine.state.fps
                );
                if (ok) {
                    activeAccessMode = "direct_camera";
                    compatibilityNote = "Direct Camera2 streaming (zero-APK mode).";
                }
            }
            sendTelemetry();
        } else if ("touch_event".equals(action)) {
            if ("screen_mirror".equals(activeAccessMode)) {
                handleTouchEvent(cmd);
            }
        } else if ("shutdown".equals(action)) {
            running.set(false);
            closeActiveClientLocked();
            System.exit(0);
        } else {
            if ("screen_mirror".equals(activeAccessMode)) {
                if ("set_bitrate".equals(action)) {
                    mirrorFallback.updateBitrate(cmd.optInt("bitrateKbps", 8000));
                } else if ("request_keyframe".equals(action)) {
                    mirrorFallback.requestKeyFrame();
                }
            } else {
                cameraEngine.applyControlCommand(cmd);
            }
        }
    }

    private void sendTelemetry() {
        DataOutputStream out = activeOut;
        if (out == null) return;
        try {
            JSONObject obj = new JSONObject();
            obj.put("batteryPct", getBatteryPct());
            obj.put("accessMode", activeAccessMode);
            obj.put("compatibilityNote", compatibilityNote);
            obj.put("cameraId", cameraEngine.state.cameraId);
            obj.put("width", cameraEngine.state.width);
            obj.put("height", cameraEngine.state.height);
            obj.put("fps", cameraEngine.state.fps);
            obj.put("bitrateKbps", cameraEngine.state.bitrateKbps);
            obj.put("zoom", cameraEngine.state.zoom);
            obj.put("torch", cameraEngine.state.torch);
            obj.put("aeMode", cameraEngine.state.aeMode);
            obj.put("afMode", cameraEngine.state.afMode);
            obj.put("wbMode", cameraEngine.state.wbMode);
            WireCodec.writePacket(out, WireCodec.TELEMETRY_PUSH, 0L, obj.toString().getBytes(StandardCharsets.UTF_8));
        } catch (Throwable ignored) {}
    }

    private void sendTelemetryError(String code, String message) {
        DataOutputStream out = activeOut;
        if (out == null) return;
        try {
            JSONObject obj = new JSONObject();
            obj.put("errorCode", code);
            obj.put("errorMessage", message);
            WireCodec.writePacket(out, WireCodec.TELEMETRY_PUSH, 0L, obj.toString().getBytes(StandardCharsets.UTF_8));
        } catch (Throwable ignored) {}
    }

    private int getBatteryPct() {
        try {
            BatteryManager bm = (BatteryManager) context.getSystemService(Context.BATTERY_SERVICE);
            if (bm != null) {
                int pct = bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY);
                if (pct >= 0 && pct <= 100) return pct;
            }
        } catch (Throwable ignored) {}
        try {
            File f = new File("/sys/class/power_supply/battery/capacity");
            if (f.exists()) {
                try (FileInputStream fis = new FileInputStream(f)) {
                    byte[] buf = new byte[16];
                    int n = fis.read(buf);
                    if (n > 0) return Integer.parseInt(new String(buf, 0, n, StandardCharsets.US_ASCII).trim());
                }
            }
        } catch (Throwable ignored) {}
        return -1;
    }

    private long touchDownTimeMs = 0;

    private void handleTouchEvent(JSONObject cmd) {
        try {
            double nx = Math.max(0.0, Math.min(1.0, cmd.optDouble("nx", 0.5)));
            double ny = Math.max(0.0, Math.min(1.0, cmd.optDouble("ny", 0.5)));
            String act = cmd.optString("act", "down");
            int dispW = 1080;
            int dispH = 2400;
            try {
                android.view.WindowManager wm = (android.view.WindowManager) context.getSystemService(Context.WINDOW_SERVICE);
                if (wm != null) {
                    android.graphics.Point pt = new android.graphics.Point();
                    wm.getDefaultDisplay().getRealSize(pt);
                    if (pt.x > 0 && pt.y > 0) { dispW = pt.x; dispH = pt.y; }
                }
            } catch (Throwable ignored) {}

            float x = (float) (nx * dispW);
            float y = (float) (ny * dispH);
            long now = android.os.SystemClock.uptimeMillis();
            int actionCode = android.view.MotionEvent.ACTION_DOWN;
            if ("down".equals(act)) {
                touchDownTimeMs = now;
                actionCode = android.view.MotionEvent.ACTION_DOWN;
            } else if ("move".equals(act)) {
                actionCode = android.view.MotionEvent.ACTION_MOVE;
            } else if ("up".equals(act)) {
                actionCode = android.view.MotionEvent.ACTION_UP;
            }

            android.view.MotionEvent ev = android.view.MotionEvent.obtain(
                touchDownTimeMs > 0 ? touchDownTimeMs : now, now, actionCode, x, y, 0
            );
            ev.setSource(android.view.InputDevice.SOURCE_TOUCHSCREEN);
            Class<?> imCls = Class.forName("android.hardware.input.InputManager");
            Object im = imCls.getMethod("getInstance").invoke(null);
            imCls.getMethod("injectInputEvent", android.view.InputEvent.class, int.class).invoke(im, ev, 0);
            ev.recycle();
        } catch (Throwable ignored) {}
    }
}
