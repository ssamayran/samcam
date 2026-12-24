package com.samcam.server;

import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaFormat;
import android.os.Build;
import android.os.Bundle;
import android.view.Surface;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.util.concurrent.atomic.AtomicBoolean;

public final class HardwareVideoEncoder {
    public interface FrameCallback {
        void onEncodedFrame(long ptsUs, boolean isKeyFrame, boolean isHevc, byte[] nalBytes);
    }

    public final int width;
    public final int height;
    public final int fps;
    public final int bitrateBps;
    public final boolean useHevc;

    private final FrameCallback callback;
    private final AtomicBoolean running = new AtomicBoolean(false);
    private MediaCodec codec;
    private Surface inputSurface;
    private Thread drainThread;
    private volatile byte[] configBytes;

    public HardwareVideoEncoder(int width, int height, int fps, int bitrateBps, boolean useHevc, FrameCallback callback) {
        this.width = width;
        this.height = height;
        this.fps = fps;
        this.bitrateBps = bitrateBps;
        this.useHevc = useHevc;
        this.callback = callback;
    }

    public static boolean isHevcHardwareSupported() {
        try {
            MediaCodecList list = new MediaCodecList(MediaCodecList.REGULAR_CODECS);
            for (MediaCodecInfo info : list.getCodecInfos()) {
                if (!info.isEncoder()) continue;
                boolean hw = Build.VERSION.SDK_INT >= 29
                    ? info.isHardwareAccelerated()
                    : !info.getName().startsWith("OMX.google.");
                if (!hw) continue;
                for (String t : info.getSupportedTypes()) {
                    if (MediaFormat.MIMETYPE_VIDEO_HEVC.equalsIgnoreCase(t)) return true;
                }
            }
        } catch (Throwable ignored) {}
        return false;
    }

    public Surface start() throws Exception {
        final String mime = (useHevc && isHevcHardwareSupported())
            ? MediaFormat.MIMETYPE_VIDEO_HEVC
            : MediaFormat.MIMETYPE_VIDEO_AVC;
        final boolean actualHevc = MediaFormat.MIMETYPE_VIDEO_HEVC.equals(mime);

        MediaFormat format = MediaFormat.createVideoFormat(mime, width, height);
        format.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
        format.setInteger(MediaFormat.KEY_BIT_RATE, bitrateBps);
        format.setInteger(MediaFormat.KEY_FRAME_RATE, fps);
        format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1);
        format.setInteger(MediaFormat.KEY_BITRATE_MODE, MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_VBR);
        format.setInteger(MediaFormat.KEY_PRIORITY, 0);
        if (Build.VERSION.SDK_INT >= 29) {
            format.setInteger(MediaFormat.KEY_MAX_B_FRAMES, 0);
        }
        if (Build.VERSION.SDK_INT >= 30) {
            format.setInteger(MediaFormat.KEY_LOW_LATENCY, 1);
        }
        format.setInteger(MediaFormat.KEY_OPERATING_RATE, fps * 2);

        MediaCodec mc = createPreferredEncoder(mime);
        try {
            mc.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
        } catch (Throwable t) {
            format.setInteger(MediaFormat.KEY_OPERATING_RATE, fps);
            mc.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
        }
        Surface surf = mc.createInputSurface();
        mc.start();

        this.codec = mc;
        this.inputSurface = surf;
        this.configBytes = null;
        this.running.set(true);

        Thread dt = new Thread(() -> drainLoop(mc, actualHevc), "SamcamEncoderDrain");
        dt.setPriority(Thread.MAX_PRIORITY);
        dt.start();
        this.drainThread = dt;
        return surf;
    }

    private static MediaCodec createPreferredEncoder(String mime) throws Exception {
        MediaCodecList list = new MediaCodecList(MediaCodecList.REGULAR_CODECS);
        for (MediaCodecInfo info : list.getCodecInfos()) {
            if (!info.isEncoder()) continue;
            boolean hw = Build.VERSION.SDK_INT >= 29
                ? info.isHardwareAccelerated()
                : !info.getName().startsWith("OMX.google.");
            if (!hw) continue;
            for (String t : info.getSupportedTypes()) {
                if (mime.equalsIgnoreCase(t)) {
                    return MediaCodec.createByCodecName(info.getName());
                }
            }
        }
        return MediaCodec.createEncoderByType(mime);
    }

    private void drainLoop(MediaCodec mc, boolean actualHevc) {
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        while (running.get()) {
            try {
                int idx = mc.dequeueOutputBuffer(info, 15_000);
                if (idx == MediaCodec.INFO_TRY_AGAIN_LATER) continue;
                if (idx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    MediaFormat fmt = mc.getOutputFormat();
                    ByteArrayOutputStream baos = new ByteArrayOutputStream();
                    appendCsd(fmt.getByteBuffer("csd-0"), baos);
                    appendCsd(fmt.getByteBuffer("csd-1"), baos);
                    if (baos.size() > 0) configBytes = baos.toByteArray();
                    continue;
                }
                if (idx >= 0) {
                    ByteBuffer outBuf = mc.getOutputBuffer(idx);
                    if (outBuf != null && info.size > 0) {
                        outBuf.position(info.offset);
                        outBuf.limit(info.offset + info.size);
                        byte[] bytes = new byte[info.size];
                        outBuf.get(bytes);

                        boolean isConfig = (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0;
                        boolean isKey = (info.flags & MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0;
                        if (isConfig) {
                            configBytes = bytes;
                        } else if (isKey && configBytes != null) {
                            byte[] combined = new byte[configBytes.length + bytes.length];
                            System.arraycopy(configBytes, 0, combined, 0, configBytes.length);
                            System.arraycopy(bytes, 0, combined, configBytes.length, bytes.length);
                            callback.onEncodedFrame(info.presentationTimeUs, true, actualHevc, combined);
                        } else {
                            callback.onEncodedFrame(info.presentationTimeUs, isKey, actualHevc, bytes);
                        }
                    }
                    mc.releaseOutputBuffer(idx, false);
                }
            } catch (Throwable ignored) {
                if (running.get()) break;
            }
        }
    }

    private static void appendCsd(ByteBuffer bb, ByteArrayOutputStream out) {
        if (bb == null) return;
        ByteBuffer dup = bb.duplicate();
        byte[] arr = new byte[dup.remaining()];
        dup.get(arr);
        out.write(arr, 0, arr.length);
    }

    public void updateBitrate(int newBitrateBps) {
        MediaCodec mc = this.codec;
        if (mc == null) return;
        try {
            Bundle b = new Bundle();
            b.putInt(MediaCodec.PARAMETER_KEY_VIDEO_BITRATE, newBitrateBps);
            mc.setParameters(b);
        } catch (Throwable ignored) {}
    }

    public void requestKeyFrame() {
        MediaCodec mc = this.codec;
        if (mc == null) return;
        try {
            Bundle b = new Bundle();
            b.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0);
            mc.setParameters(b);
        } catch (Throwable ignored) {}
    }

    public void stop() {
        running.set(false);
        try { if (codec != null) codec.signalEndOfInputStream(); } catch (Throwable ignored) {}
        try { if (drainThread != null) drainThread.join(800); } catch (Throwable ignored) {}
        drainThread = null;
        try { if (codec != null) codec.stop(); } catch (Throwable ignored) {}
        try { if (codec != null) codec.release(); } catch (Throwable ignored) {}
        codec = null;
        try { if (inputSurface != null) inputSurface.release(); } catch (Throwable ignored) {}
        inputSurface = null;
    }
}
