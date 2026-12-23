package com.samcam.companion.media

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaCodecList
import android.media.MediaFormat
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.Surface
import java.io.ByteArrayOutputStream
import java.util.concurrent.atomic.AtomicBoolean

class HardwareVideoEncoder(
    val width: Int,
    val height: Int,
    val fps: Int,
    val bitrateBps: Int,
    val useHevc: Boolean,
    private val onEncodedUnit: (ptsUs: Long, isKeyFrame: Boolean, isHevc: Boolean, data: ByteArray) -> Unit
) {
    companion object {
        private const val TAG = "SamcamEncoder"

        fun isHevcHardwareSupported(): Boolean {
            val list = MediaCodecList(MediaCodecList.REGULAR_CODECS)
            return list.codecInfos.any { info ->
                info.isEncoder &&
                    info.supportedTypes.any { it.equals(MediaFormat.MIMETYPE_VIDEO_HEVC, ignoreCase = true) } &&
                    (if (Build.VERSION.SDK_INT >= 29) info.isHardwareAccelerated else !info.name.startsWith("OMX.google."))
            }
        }
    }

    private var codec: MediaCodec? = null
    private var inputSurface: Surface? = null
    private val running = AtomicBoolean(false)
    private var drainThread: Thread? = null
    private var configBytes: ByteArray? = null

    fun start(): Surface {
        val mime = if (useHevc && isHevcHardwareSupported()) {
            MediaFormat.MIMETYPE_VIDEO_HEVC
        } else {
            MediaFormat.MIMETYPE_VIDEO_AVC
        }
        val actualHevc = (mime == MediaFormat.MIMETYPE_VIDEO_HEVC)

        val format = MediaFormat.createVideoFormat(mime, width, height).apply {
            setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface)
            setInteger(MediaFormat.KEY_BIT_RATE, bitrateBps)
            setInteger(MediaFormat.KEY_FRAME_RATE, fps)
            setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1)
            setInteger(MediaFormat.KEY_BITRATE_MODE, MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR)
            setInteger(MediaFormat.KEY_PRIORITY, 0) // Real-time
            if (Build.VERSION.SDK_INT >= 30) {
                setInteger(MediaFormat.KEY_LOW_LATENCY, 1)
            }
            if (Build.VERSION.SDK_INT >= 23) {
                setInteger(MediaFormat.KEY_OPERATING_RATE, fps)
            }
        }

        val mc = createPreferredCodec(mime)
        mc.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
        val surface = mc.createInputSurface()
        mc.start()

        codec = mc
        inputSurface = surface
        configBytes = null
        running.set(true)

        drainThread = Thread({
            drainLoop(mc, actualHevc)
        }, "SamcamEncoderDrain").apply {
            priority = Thread.MAX_PRIORITY
            start()
        }
        return surface
    }

    private fun createPreferredCodec(mime: String): MediaCodec {
        val list = MediaCodecList(MediaCodecList.REGULAR_CODECS)
        val hw = list.codecInfos.firstOrNull { info ->
            info.isEncoder &&
                info.supportedTypes.any { it.equals(mime, ignoreCase = true) } &&
                (if (Build.VERSION.SDK_INT >= 29) info.isHardwareAccelerated else !info.name.startsWith("OMX.google."))
        }
        return if (hw != null) {
            Log.i(TAG, "Selected hardware encoder: ${hw.name} ($mime)")
            MediaCodec.createByCodecName(hw.name)
        } else {
            MediaCodec.createEncoderByType(mime)
        }
    }

    private fun drainLoop(mc: MediaCodec, isHevc: Boolean) {
        val info = MediaCodec.BufferInfo()
        while (running.get()) {
            try {
                val idx = mc.dequeueOutputBuffer(info, 15_000)
                if (idx == MediaCodec.INFO_TRY_AGAIN_LATER) continue
                if (idx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    val fmt = mc.outputFormat
                    val baos = ByteArrayOutputStream()
                    fmt.getByteBuffer("csd-0")?.let { bb ->
                        val arr = ByteArray(bb.remaining())
                        bb.duplicate().get(arr)
                        baos.write(arr)
                    }
                    fmt.getByteBuffer("csd-1")?.let { bb ->
                        val arr = ByteArray(bb.remaining())
                        bb.duplicate().get(arr)
                        baos.write(arr)
                    }
                    if (baos.size() > 0) configBytes = baos.toByteArray()
                    continue
                }
                if (idx >= 0) {
                    val outBuf = mc.getOutputBuffer(idx)
                    if (outBuf != null && info.size > 0) {
                        outBuf.position(info.offset)
                        outBuf.limit(info.offset + info.size)
                        val bytes = ByteArray(info.size)
                        outBuf.get(bytes)

                        val isCodecConfig = (info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0
                        val isKey = (info.flags and MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0

                        if (isCodecConfig) {
                            configBytes = bytes
                        } else if (isKey && configBytes != null) {
                            val combined = ByteArray(configBytes!!.size + bytes.size)
                            System.arraycopy(configBytes!!, 0, combined, 0, configBytes!!.size)
                            System.arraycopy(bytes, 0, combined, configBytes!!.size, bytes.size)
                            onEncodedUnit(info.presentationTimeUs, true, isHevc, combined)
                        } else {
                            onEncodedUnit(info.presentationTimeUs, isKey, isHevc, bytes)
                        }
                    }
                    mc.releaseOutputBuffer(idx, false)
                }
            } catch (e: Exception) {
                if (running.get()) {
                    Log.w(TAG, "Encoder drain loop exception: ${e.message}")
                }
                break
            }
        }
    }

    fun updateBitrate(newBitrateBps: Int) {
        try {
            val b = Bundle().apply {
                putInt(MediaCodec.PARAMETER_KEY_VIDEO_BITRATE, newBitrateBps)
            }
            codec?.setParameters(b)
        } catch (_: Exception) {
        }
    }

    fun requestKeyFrame() {
        try {
            val b = Bundle().apply {
                putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0)
            }
            codec?.setParameters(b)
        } catch (_: Exception) {
        }
    }

    fun stop() {
        running.set(false)
        try {
            codec?.signalEndOfInputStream()
        } catch (_: Exception) {
        }
        try {
            drainThread?.join(800)
        } catch (_: Exception) {
        }
        drainThread = null
        try {
            codec?.stop()
        } catch (_: Exception) {
        }
        try {
            codec?.release()
        } catch (_: Exception) {
        }
        codec = null
        try {
            inputSurface?.release()
        } catch (_: Exception) {
        }
        inputSurface = null
    }
}
