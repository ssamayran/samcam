package com.samcam.server;

import android.content.Context;
import android.graphics.Rect;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.os.Build;
import android.os.IBinder;
import android.view.Surface;

import java.lang.reflect.Method;

/**
 * Genuine app-free fallback when an Android OEM ROM blocks UID 2000 direct Camera2 access.
 * Uses Android VirtualDisplay / SurfaceControl display mirroring to capture the phone display
 * (for example while the stock Android Camera app is open).
 */
public final class ScreenMirrorFallback {
    private final Context context;
    private final CameraEngine.VideoCallback videoCallback;
    private final CameraEngine.ErrorCallback errorCallback;

    private HardwareVideoEncoder encoder;
    private VirtualDisplay virtualDisplay;
    private IBinder surfaceControlDisplay;
    private Surface encoderSurface;

    public ScreenMirrorFallback(
        Context context,
        CameraEngine.VideoCallback videoCallback,
        CameraEngine.ErrorCallback errorCallback
    ) {
        this.context = context;
        this.videoCallback = videoCallback;
        this.errorCallback = errorCallback;
    }

    public boolean start(int width, int height, int fps, int bitrateKbps, boolean useHevc) {
        stop();
        try {
            HardwareVideoEncoder enc = new HardwareVideoEncoder(
                width, height, fps, bitrateKbps * 1000, useHevc, videoCallback::onFrame
            );
            Surface surf = enc.start();
            encoder = enc;
            encoderSurface = surf;

            DisplayManager dm = (DisplayManager) context.getSystemService(Context.DISPLAY_SERVICE);
            if (dm != null) {
                try {
                    virtualDisplay = dm.createVirtualDisplay(
                        "samcam-mirror",
                        width,
                        height,
                        160,
                        surf,
                        DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR | DisplayManager.VIRTUAL_DISPLAY_FLAG_PUBLIC
                    );
                    if (virtualDisplay != null) return true;
                } catch (Throwable ignored) {}
            }

            // Fallback to SurfaceControl reflection for Android <= 13
            if (Build.VERSION.SDK_INT <= 33 && startSurfaceControlMirror(width, height, surf)) {
                return true;
            }

            stop();
            errorCallback.onError("SCREEN_MIRROR_UNAVAILABLE",
                "OEM ROM blocked background VirtualDisplay / SurfaceControl mirror");
            return false;
        } catch (Throwable t) {
            stop();
            errorCallback.onError("SCREEN_MIRROR_FAILED",
                t.getMessage() != null ? t.getMessage() : "Screen mirror fallback failed");
            return false;
        }
    }

    private boolean startSurfaceControlMirror(int width, int height, Surface surf) {
        try {
            Class<?> sc = Class.forName("android.view.SurfaceControl");
            Method createDisplay = sc.getMethod("createDisplay", String.class, boolean.class);
            IBinder token = (IBinder) createDisplay.invoke(null, "samcam-mirror", false);
            if (token == null) return false;

            Method openTx = sc.getMethod("openTransaction");
            Method closeTx = sc.getMethod("closeTransaction");
            Method setSurf = sc.getMethod("setDisplaySurface", IBinder.class, Surface.class);
            Method setProj = sc.getMethod("setDisplayProjection", IBinder.class, int.class, Rect.class, Rect.class);
            Method setLayer = sc.getMethod("setDisplayLayerStack", IBinder.class, int.class);

            openTx.invoke(null);
            try {
                setSurf.invoke(null, token, surf);
                setProj.invoke(null, token, 0, new Rect(0, 0, width, height), new Rect(0, 0, width, height));
                setLayer.invoke(null, token, 0);
            } finally {
                closeTx.invoke(null);
            }
            surfaceControlDisplay = token;
            return true;
        } catch (Throwable t) {
            return false;
        }
    }

    public void updateBitrate(int bitrateKbps) {
        if (encoder != null) encoder.updateBitrate(bitrateKbps * 1000);
    }

    public void requestKeyFrame() {
        if (encoder != null) encoder.requestKeyFrame();
    }

    public void stop() {
        try { if (virtualDisplay != null) virtualDisplay.release(); } catch (Throwable ignored) {}
        virtualDisplay = null;
        if (surfaceControlDisplay != null) {
            try {
                Class<?> sc = Class.forName("android.view.SurfaceControl");
                sc.getMethod("destroyDisplay", IBinder.class).invoke(null, surfaceControlDisplay);
            } catch (Throwable ignored) {}
            surfaceControlDisplay = null;
        }
        if (encoder != null) encoder.stop();
        encoder = null;
        encoderSurface = null;
    }
}
