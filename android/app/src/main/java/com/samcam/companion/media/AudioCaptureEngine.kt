package com.samcam.companion.media

import android.annotation.SuppressLint
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.media.audiofx.AcousticEchoCanceler
import android.media.audiofx.NoiseSuppressor
import android.util.Log
import java.util.concurrent.atomic.AtomicBoolean

class AudioCaptureEngine(
    private val onAudioChunk: (ptsUs: Long, sampleRate: Int, channels: Int, data: ByteArray, length: Int) -> Unit
) {
    companion object {
        private const val TAG = "SamcamAudio"
        const val SAMPLE_RATE = 48000
        const val CHANNELS = 1
    }

    private val running = AtomicBoolean(false)
    private var thread: Thread? = null
    private var recorder: AudioRecord? = null
    private var aec: AcousticEchoCanceler? = null
    private var ns: NoiseSuppressor? = null

    @Volatile
    var muted: Boolean = false

    @SuppressLint("MissingPermission")
    fun start(enableNoiseSuppression: Boolean, enableEchoCancel: Boolean) {
        if (running.get()) return
        val minBuf = AudioRecord.getMinBufferSize(
            SAMPLE_RATE,
            AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT
        ).coerceAtLeast(3840)

        val source = if (enableEchoCancel) {
            MediaRecorder.AudioSource.VOICE_COMMUNICATION
        } else {
            MediaRecorder.AudioSource.CAMCORDER
        }

        val ar = try {
            AudioRecord(source, SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, minBuf * 2)
        } catch (e: Exception) {
            Log.e(TAG, "AudioRecord init failed: ${e.message}")
            return
        }
        if (ar.state != AudioRecord.STATE_INITIALIZED) {
            ar.release()
            return
        }

        if (enableEchoCancel && AcousticEchoCanceler.isAvailable()) {
            aec = AcousticEchoCanceler.create(ar.audioSessionId)?.apply { enabled = true }
        }
        if (enableNoiseSuppression && NoiseSuppressor.isAvailable()) {
            ns = NoiseSuppressor.create(ar.audioSessionId)?.apply { enabled = true }
        }

        recorder = ar
        running.set(true)
        ar.startRecording()

        thread = Thread({
            val chunk = ByteArray(1920) // 20ms @ 48kHz mono 16-bit
            while (running.get()) {
                val read = ar.read(chunk, 0, chunk.size)
                if (read > 0) {
                    val ptsUs = System.nanoTime() / 1000L
                    if (muted) {
                        chunk.fill(0, 0, read)
                    }
                    onAudioChunk(ptsUs, SAMPLE_RATE, CHANNELS, chunk, read)
                }
            }
        }, "SamcamAudioCapture").apply { start() }
    }

    fun stop() {
        running.set(false)
        try {
            thread?.join(500)
        } catch (_: Exception) {
        }
        thread = null
        try {
            aec?.release()
        } catch (_: Exception) {
        }
        aec = null
        try {
            ns?.release()
        } catch (_: Exception) {
        }
        ns = null
        try {
            recorder?.stop()
        } catch (_: Exception) {
        }
        try {
            recorder?.release()
        } catch (_: Exception) {
        }
        recorder = null
    }
}
