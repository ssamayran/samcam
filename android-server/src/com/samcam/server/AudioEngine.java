package com.samcam.server;

import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaRecorder;
import android.media.audiofx.AcousticEchoCanceler;
import android.media.audiofx.NoiseSuppressor;

import java.util.Arrays;
import java.util.concurrent.atomic.AtomicBoolean;

public final class AudioEngine {
    public interface AudioCallback {
        void onAudioChunk(long ptsUs, int sampleRate, int channels, byte[] pcm, int len);
    }

    public static final int SAMPLE_RATE = 48000;
    public static final int CHANNELS = 1;

    private final AudioCallback callback;
    private final AtomicBoolean running = new AtomicBoolean(false);
    private Thread captureThread;
    private AudioRecord recorder;
    private AcousticEchoCanceler aec;
    private NoiseSuppressor ns;
    public volatile boolean muted = false;

    public AudioEngine(AudioCallback callback) {
        this.callback = callback;
    }

    public synchronized void start(boolean enableNs, boolean enableAec) {
        if (running.get()) return;
        int minBuf = Math.max(
            3840,
            AudioRecord.getMinBufferSize(SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)
        );

        int[] sources = enableAec
            ? new int[]{MediaRecorder.AudioSource.VOICE_COMMUNICATION, MediaRecorder.AudioSource.CAMCORDER, MediaRecorder.AudioSource.MIC}
            : new int[]{MediaRecorder.AudioSource.CAMCORDER, MediaRecorder.AudioSource.MIC};

        AudioRecord chosen = null;
        for (int src : sources) {
            try {
                AudioRecord candidate = new AudioRecord(
                    src, SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, minBuf * 2
                );
                if (candidate.getState() == AudioRecord.STATE_INITIALIZED) {
                    chosen = candidate;
                    break;
                }
                candidate.release();
            } catch (Throwable ignored) {}
        }
        if (chosen == null) return;

        try {
            if (enableAec && AcousticEchoCanceler.isAvailable()) {
                aec = AcousticEchoCanceler.create(chosen.getAudioSessionId());
                if (aec != null) aec.setEnabled(true);
            }
        } catch (Throwable ignored) {}
        try {
            if (enableNs && NoiseSuppressor.isAvailable()) {
                ns = NoiseSuppressor.create(chosen.getAudioSessionId());
                if (ns != null) ns.setEnabled(true);
            }
        } catch (Throwable ignored) {}

        recorder = chosen;
        final AudioRecord activeRecorder = chosen;
        running.set(true);
        activeRecorder.startRecording();

        Thread t = new Thread(() -> {
            byte[] chunk = new byte[1920]; // 20ms @ 48kHz mono PCM16
            while (running.get()) {
                try {
                    int read = activeRecorder.read(chunk, 0, chunk.length);
                    if (read > 0) {
                        long ptsUs = System.nanoTime() / 1000L;
                        if (muted) Arrays.fill(chunk, 0, read, (byte) 0);
                        callback.onAudioChunk(ptsUs, SAMPLE_RATE, CHANNELS, chunk, read);
                    }
                } catch (Throwable ignored) {
                    if (running.get()) break;
                }
            }
        }, "SamcamAudioCapture");
        t.start();
        captureThread = t;
    }

    public synchronized void stop() {
        running.set(false);
        try { if (captureThread != null) captureThread.join(500); } catch (Throwable ignored) {}
        captureThread = null;
        try { if (aec != null) aec.release(); } catch (Throwable ignored) {}
        aec = null;
        try { if (ns != null) ns.release(); } catch (Throwable ignored) {}
        ns = null;
        try { if (recorder != null) recorder.stop(); } catch (Throwable ignored) {}
        try { if (recorder != null) recorder.release(); } catch (Throwable ignored) {}
        recorder = null;
    }
}
