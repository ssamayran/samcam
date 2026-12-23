package com.samcam.companion.protocol

import org.json.JSONArray
import org.json.JSONObject
import java.io.DataInputStream
import java.io.DataOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder

object WireTypes {
    const val HANDSHAKE_REQ: Byte = 0x01
    const val HANDSHAKE_RESP: Byte = 0x02
    const val VIDEO_FRAME: Byte = 0x10
    const val AUDIO_FRAME: Byte = 0x11
    const val SEG_MASK_FRAME: Byte = 0x12
    const val CONTROL_CMD: Byte = 0x20
    const val TELEMETRY_PUSH: Byte = 0x21
    const val PING: Byte = 0x30
    const val PONG: Byte = 0x31

    const val TCP_PORT = 27183
    const val UDP_DISCOVERY_PORT = 27185
}

data class CameraCapabilityInfo(
    val id: String,
    val label: String,
    val lensType: String, // "front", "wide", "ultrawide", "telephoto", "external"
    val facing: String,
    val focalLengthMm: Float,
    val isLogicalMultiCam: Boolean,
    val physicalIds: List<String>,
    val resolutions: List<String>, // e.g. ["3840x2160", "1920x1080", "1280x720", "854x480", "640x480"]
    val fpsOptions: List<Int>,
    val supportsHevc: Boolean,
    val minZoom: Float,
    val maxZoom: Float,
    val supportsExposureComp: Boolean,
    val evMin: Int,
    val evMax: Int,
    val evStep: Float,
    val supportsManualExposure: Boolean,
    val isoMin: Int,
    val isoMax: Int,
    val shutterMinNs: Long,
    val shutterMaxNs: Long,
    val supportsAeLock: Boolean,
    val supportsAutoFocus: Boolean,
    val supportsContinuousFocus: Boolean,
    val supportsManualFocus: Boolean,
    val minFocusDistance: Float, // diopters (0.0 = fixed focus)
    val wbModes: List<String>,   // ["auto", "daylight", "cloudy", "tungsten", "fluorescent"]
    val supportsManualWb: Boolean,
    val supportsTorch: Boolean,
    val supportsHdr: Boolean,
    val supportsOis: Boolean,
    val supportsEis: Boolean,
    val supportsFaceDetection: Boolean
) {
    fun toJson(): JSONObject {
        return JSONObject().apply {
            put("id", id)
            put("label", label)
            put("lensType", lensType)
            put("facing", facing)
            put("focalLengthMm", focalLengthMm.toDouble())
            put("isLogicalMultiCam", isLogicalMultiCam)
            put("physicalIds", JSONArray(physicalIds))
            put("resolutions", JSONArray(resolutions))
            put("fpsOptions", JSONArray(fpsOptions))
            put("supportsHevc", supportsHevc)
            put("minZoom", minZoom.toDouble())
            put("maxZoom", maxZoom.toDouble())
            put("supportsExposureComp", supportsExposureComp)
            put("evMin", evMin)
            put("evMax", evMax)
            put("evStep", evStep.toDouble())
            put("supportsManualExposure", supportsManualExposure)
            put("isoMin", isoMin)
            put("isoMax", isoMax)
            put("shutterMinNs", shutterMinNs)
            put("shutterMaxNs", shutterMaxNs)
            put("supportsAeLock", supportsAeLock)
            put("supportsAutoFocus", supportsAutoFocus)
            put("supportsContinuousFocus", supportsContinuousFocus)
            put("supportsManualFocus", supportsManualFocus)
            put("minFocusDistance", minFocusDistance.toDouble())
            put("wbModes", JSONArray(wbModes))
            put("supportsManualWb", supportsManualWb)
            put("supportsTorch", supportsTorch)
            put("supportsHdr", supportsHdr)
            put("supportsOis", supportsOis)
            put("supportsEis", supportsEis)
            put("supportsFaceDetection", supportsFaceDetection)
        }
    }
}

data class PacketFrame(val type: Byte, val ptsUs: Long, val payload: ByteArray)

object WireCodec {
    fun writePacket(out: DataOutputStream, type: Byte, ptsUs: Long, payload: ByteArray, length: Int = payload.size) {
        synchronized(out) {
            out.writeByte(type.toInt())
            out.writeInt(length)
            out.writeLong(ptsUs)
            if (length > 0) {
                out.write(payload, 0, length)
            }
            out.flush()
        }
    }

    fun writeVideoPacket(
        out: DataOutputStream,
        ptsUs: Long,
        isKeyframe: Boolean,
        isHevc: Boolean,
        width: Int,
        height: Int,
        nalBytes: ByteArray
    ) {
        val headerSize = 5
        val flags = ((if (isKeyframe) 1 else 0) or (if (isHevc) 2 else 0)).toByte()
        synchronized(out) {
            out.writeByte(WireTypes.VIDEO_FRAME.toInt())
            out.writeInt(headerSize + nalBytes.size)
            out.writeLong(ptsUs)
            out.writeByte(flags.toInt())
            out.writeShort(width)
            out.writeShort(height)
            out.write(nalBytes)
            out.flush()
        }
    }

    fun writeAudioPacket(
        out: DataOutputStream,
        ptsUs: Long,
        sampleRate: Int,
        channels: Int,
        pcmBytes: ByteArray,
        pcmLen: Int
    ) {
        synchronized(out) {
            out.writeByte(WireTypes.AUDIO_FRAME.toInt())
            out.writeInt(5 + pcmLen)
            out.writeLong(ptsUs)
            out.writeInt(sampleRate)
            out.writeByte(channels)
            out.write(pcmBytes, 0, pcmLen)
            out.flush()
        }
    }

    fun writeSegMaskPacket(
        out: DataOutputStream,
        ptsUs: Long,
        mw: Int,
        mh: Int,
        maskBytes: ByteArray
    ) {
        synchronized(out) {
            out.writeByte(WireTypes.SEG_MASK_FRAME.toInt())
            out.writeInt(4 + maskBytes.size)
            out.writeLong(ptsUs)
            out.writeShort(mw)
            out.writeShort(mh)
            out.write(maskBytes)
            out.flush()
        }
    }

    fun readPacket(input: DataInputStream): PacketFrame {
        val type = input.readByte()
        val len = input.readInt()
        if (len < 0 || len > 32 * 1024 * 1024) {
            throw IllegalStateException("Invalid packet length: $len")
        }
        val ptsUs = input.readLong()
        val payload = ByteArray(len)
        if (len > 0) {
            input.readFully(payload)
        }
        return PacketFrame(type, ptsUs, payload)
    }
}
