package com.samcam.companion.camera

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Rect
import android.graphics.SurfaceTexture
import android.hardware.camera2.*
import android.hardware.camera2.params.MeteringRectangle
import android.hardware.camera2.params.OutputConfiguration
import android.hardware.camera2.params.RggbChannelVector
import android.hardware.camera2.params.SessionConfiguration
import android.media.ImageReader
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import android.util.Range
import android.util.Size
import android.view.Surface
import com.google.mlkit.vision.common.InputImage
import com.google.mlkit.vision.segmentation.Segmentation
import com.google.mlkit.vision.segmentation.Segmenter
import com.google.mlkit.vision.segmentation.selfie.SelfieSegmenterOptions
import com.samcam.companion.media.HardwareVideoEncoder
import com.samcam.companion.protocol.CameraCapabilityInfo
import org.json.JSONObject
import java.util.concurrent.Executor
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.abs
import kotlin.math.roundToInt

data class CameraRuntimeState(
    var cameraId: String = "0",
    var width: Int = 1920,
    var height: Int = 1080,
    var fps: Int = 30,
    var bitrateKbps: Int = 8000,
    var useHevc: Boolean = false,
    var zoom: Float = 1.0f,
    var aeMode: String = "auto",        // "auto", "manual"
    var aeLock: Boolean = false,
    var evIndex: Int = 0,
    var iso: Int = 400,
    var shutterNs: Long = 16_666_666L,
    var afMode: String = "continuous",  // "continuous", "auto", "manual"
    var focusDistance: Float = 0.0f,
    var wbMode: String = "auto",        // "auto", "daylight", "cloudy", "tungsten", "fluorescent", "manual"
    var wbKelvin: Int = 5500,
    var wbTint: Float = 0.0f,
    var torch: Boolean = false,
    var hdr: Boolean = false,
    var stabilization: String = "off",  // "off", "ois", "eis"
    var faceDetect: Boolean = true,
    var phoneSegmentation: Boolean = false
)

class Camera2Controller(
    private val context: Context,
    private val onEncodedVideo: (ptsUs: Long, isKey: Boolean, isHevc: Boolean, bytes: ByteArray) -> Unit,
    private val onSegMask: (ptsUs: Long, mw: Int, mh: Int, mask: ByteArray) -> Unit,
    private val onError: (code: String, message: String) -> Unit
) {
    companion object {
        private const val TAG = "SamcamCamera2"
        private val CANDIDATE_SIZES = listOf(
            3840 to 2160,
            2560 to 1440,
            1920 to 1080,
            1280 to 720,
            854 to 480,
            640 to 480
        )
        private val CANDIDATE_FPS = listOf(24, 25, 30, 50, 60)
    }

    private val cameraManager = context.getSystemService(Context.CAMERA_SERVICE) as CameraManager
    private var bgThread: HandlerThread? = null
    private var bgHandler: Handler? = null
    private val mlExecutor: Executor = Executors.newSingleThreadExecutor()

    private var cameraDevice: CameraDevice? = null
    private var captureSession: CameraCaptureSession? = null
    private var requestBuilder: CaptureRequest.Builder? = null
    private var encoder: HardwareVideoEncoder? = null
    private var encoderSurface: Surface? = null
    private var previewSurface: Surface? = null
    private var segImageReader: ImageReader? = null
    private var segmenter: Segmenter? = null
    private val segBusy = AtomicBoolean(false)

    val state = CameraRuntimeState()
    private val lock = Any()
    private var cachedCapabilities: List<CameraCapabilityInfo> = emptyList()
    private var activeCharacteristics: CameraCharacteristics? = null

    fun setPreviewSurface(surface: Surface?) {
        synchronized(lock) {
            previewSurface = surface
            if (cameraDevice != null && encoderSurface != null) {
                startSessionLocked()
            }
        }
    }

    fun inspectAllCameras(): List<CameraCapabilityInfo> {
        val out = mutableListOf<CameraCapabilityInfo>()
        val hevcSupported = HardwareVideoEncoder.isHevcHardwareSupported()
        val seenIds = mutableSetOf<String>()

        fun buildCap(camId: String, logicalParent: String?): CameraCapabilityInfo? {
            if (!seenIds.add(camId)) return null
            return try {
                val cc = cameraManager.getCameraCharacteristics(camId)
                val facingCode = cc.get(CameraCharacteristics.LENS_FACING) ?: CameraCharacteristics.LENS_FACING_BACK
                val facingStr = when (facingCode) {
                    CameraCharacteristics.LENS_FACING_FRONT -> "front"
                    CameraCharacteristics.LENS_FACING_EXTERNAL -> "external"
                    else -> "back"
                }
                val focalLengths = cc.get(CameraCharacteristics.LENS_INFO_AVAILABLE_FOCAL_LENGTHS) ?: floatArrayOf(4.0f)
                val focal = focalLengths.firstOrNull() ?: 4.0f

                // Infer physical lens role from focal length & 35mm crop factor
                val sensorSize = cc.get(CameraCharacteristics.SENSOR_INFO_PHYSICAL_SIZE)
                val fovFocal35 = if (sensorSize != null && sensorSize.width > 0f) {
                    focal * (36.0f / sensorSize.width)
                } else {
                    focal * 6.5f
                }

                val lensType = when {
                    facingCode == CameraCharacteristics.LENS_FACING_FRONT -> "front"
                    facingCode == CameraCharacteristics.LENS_FACING_EXTERNAL -> "external"
                    fovFocal35 < 20.5f -> "ultrawide"
                    fovFocal35 > 44.0f -> "telephoto"
                    else -> "wide"
                }

                val label = when {
                    logicalParent != null && lensType == "ultrawide" -> "Rear Ultra-Wide (${String.format("%.1f", focal)}mm)"
                    logicalParent != null && lensType == "telephoto" -> "Rear Telephoto (${String.format("%.1f", focal)}mm)"
                    logicalParent != null && lensType == "wide" -> "Rear Wide Main (${String.format("%.1f", focal)}mm)"
                    facingCode == CameraCharacteristics.LENS_FACING_FRONT -> "Front Camera (${String.format("%.1f", focal)}mm)"
                    lensType == "ultrawide" -> "Rear Ultra-Wide"
                    lensType == "telephoto" -> "Rear Telephoto"
                    else -> "Rear Main Camera"
                }

                val map = cc.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
                val hwSizes = map?.getOutputSizes(SurfaceTexture::class.java)?.toList().orEmpty()
                val supportedRes = CANDIDATE_SIZES.filter { (cw, ch) ->
                    hwSizes.any { it.width == cw && it.height == ch }
                }.map { "${it.first}x${it.second}" }.ifEmpty {
                    hwSizes.filter { it.width >= 640 && it.height >= 480 }
                        .sortedByDescending { it.width * it.height }
                        .take(4)
                        .map { "${it.width}x${it.height}" }
                }

                val fpsRanges = cc.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES)?.toList().orEmpty()
                val supportedFps = CANDIDATE_FPS.filter { f ->
                    fpsRanges.any { r -> r.lower <= f && r.upper >= f }
                }.ifEmpty { listOf(30) }

                val zoomRange: Range<Float>? = if (Build.VERSION.SDK_INT >= 30) {
                    cc.get(CameraCharacteristics.CONTROL_ZOOM_RATIO_RANGE)
                } else null
                val minZ = zoomRange?.lower ?: 1.0f
                val maxZ = zoomRange?.upper ?: (cc.get(CameraCharacteristics.SCALER_AVAILABLE_MAX_DIGITAL_ZOOM) ?: 1.0f)

                val evRange = cc.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_RANGE)
                val evStep = cc.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_STEP)?.toFloat() ?: 0.1f
                val isoRange = cc.get(CameraCharacteristics.SENSOR_INFO_SENSITIVITY_RANGE)
                val expRange = cc.get(CameraCharacteristics.SENSOR_INFO_EXPOSURE_TIME_RANGE)
                val aeModes = cc.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_MODES)?.toList().orEmpty()
                val afModes = cc.get(CameraCharacteristics.CONTROL_AF_AVAILABLE_MODES)?.toList().orEmpty()
                val minFocus = cc.get(CameraCharacteristics.LENS_INFO_MINIMUM_FOCUS_DISTANCE) ?: 0.0f
                val awbModes = cc.get(CameraCharacteristics.CONTROL_AWB_AVAILABLE_MODES)?.toList().orEmpty()
                val oisModes = cc.get(CameraCharacteristics.LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION)?.toList().orEmpty()
                val eisModes = cc.get(CameraCharacteristics.CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES)?.toList().orEmpty()
                val sceneModes = cc.get(CameraCharacteristics.CONTROL_AVAILABLE_SCENE_MODES)?.toList().orEmpty()
                val faceModes = cc.get(CameraCharacteristics.STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES)?.toList().orEmpty()

                val wbLabels = mutableListOf<String>()
                if (awbModes.contains(CameraMetadata.CONTROL_AWB_MODE_AUTO)) wbLabels.add("auto")
                if (awbModes.contains(CameraMetadata.CONTROL_AWB_MODE_DAYLIGHT)) wbLabels.add("daylight")
                if (awbModes.contains(CameraMetadata.CONTROL_AWB_MODE_CLOUDY_DAYLIGHT)) wbLabels.add("cloudy")
                if (awbModes.contains(CameraMetadata.CONTROL_AWB_MODE_INCANDESCENT)) wbLabels.add("tungsten")
                if (awbModes.contains(CameraMetadata.CONTROL_AWB_MODE_FLUORESCENT)) wbLabels.add("fluorescent")

                val caps = cc.get(CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES)?.toList().orEmpty()
                val manualSensor = caps.contains(CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES_MANUAL_SENSOR)
                val manualPost = caps.contains(CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES_MANUAL_POST_PROCESSING)
                val isLogical = caps.contains(CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES_LOGICAL_MULTI_CAMERA)
                val physIds = if (Build.VERSION.SDK_INT >= 28 && isLogical) {
                    cc.physicalCameraIds.toList()
                } else emptyList()

                CameraCapabilityInfo(
                    id = camId,
                    label = label,
                    lensType = lensType,
                    facing = facingStr,
                    focalLengthMm = focal,
                    isLogicalMultiCam = isLogical,
                    physicalIds = physIds,
                    resolutions = supportedRes,
                    fpsOptions = supportedFps,
                    supportsHevc = hevcSupported,
                    minZoom = minZ,
                    maxZoom = maxZ,
                    supportsExposureComp = evRange != null && (evRange.lower < 0 || evRange.upper > 0),
                    evMin = evRange?.lower ?: 0,
                    evMax = evRange?.upper ?: 0,
                    evStep = evStep,
                    supportsManualExposure = manualSensor && aeModes.contains(CameraMetadata.CONTROL_AE_MODE_OFF) && isoRange != null,
                    isoMin = isoRange?.lower ?: 100,
                    isoMax = isoRange?.upper ?: 3200,
                    shutterMinNs = expRange?.lower ?: 100_000L,
                    shutterMaxNs = expRange?.upper ?: 33_333_333L,
                    supportsAeLock = cc.get(CameraCharacteristics.CONTROL_AE_LOCK_AVAILABLE) == true,
                    supportsAutoFocus = afModes.contains(CameraMetadata.CONTROL_AF_MODE_AUTO),
                    supportsContinuousFocus = afModes.contains(CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_VIDEO),
                    supportsManualFocus = afModes.contains(CameraMetadata.CONTROL_AF_MODE_OFF) && minFocus > 0f,
                    minFocusDistance = minFocus,
                    wbModes = wbLabels,
                    supportsManualWb = manualPost,
                    supportsTorch = cc.get(CameraCharacteristics.FLASH_INFO_AVAILABLE) == true,
                    supportsHdr = sceneModes.contains(CameraMetadata.CONTROL_SCENE_MODE_HDR),
                    supportsOis = oisModes.contains(CameraMetadata.LENS_OPTICAL_STABILIZATION_MODE_ON),
                    supportsEis = eisModes.contains(CameraMetadata.CONTROL_VIDEO_STABILIZATION_MODE_ON),
                    supportsFaceDetection = faceModes.any { it != CameraMetadata.STATISTICS_FACE_DETECT_MODE_OFF }
                )
            } catch (e: Exception) {
                Log.w(TAG, "Failed inspecting camera $camId: ${e.message}")
                null
            }
        }

        for (id in cameraManager.cameraIdList) {
            val cap = buildCap(id, null)
            if (cap != null) {
                out.add(cap)
                for (pid in cap.physicalIds) {
                    buildCap(pid, id)?.let { out.add(it) }
                }
            }
        }
        cachedCapabilities = out
        return out
    }

    @SuppressLint("MissingPermission")
    fun startStream(camId: String = state.cameraId, width: Int = state.width, height: Int = state.height, fps: Int = state.fps) {
        synchronized(lock) {
            stopStreamLocked()
            ensureBgThread()

            if (cachedCapabilities.isEmpty()) inspectAllCameras()
            val cap = cachedCapabilities.firstOrNull { it.id == camId }
                ?: cachedCapabilities.firstOrNull()
            if (cap == null) {
                onError("NO_CAMERA", "No usable camera hardware found on Android device")
                return
            }

            state.cameraId = cap.id
            // Clamp resolution & FPS to hardware-supported values
            val chosenRes = if (cap.resolutions.contains("${width}x${height}")) {
                width to height
            } else {
                val fallback = cap.resolutions.firstOrNull { it == "1280x720" }
                    ?: cap.resolutions.firstOrNull()
                    ?: "1280x720"
                val parts = fallback.split("x")
                parts[0].toInt() to parts[1].toInt()
            }
            state.width = chosenRes.first
            state.height = chosenRes.second
            state.fps = if (cap.fpsOptions.contains(fps)) fps else (cap.fpsOptions.firstOrNull() ?: 30)

            activeCharacteristics = cameraManager.getCameraCharacteristics(state.cameraId)

            val enc = HardwareVideoEncoder(
                width = state.width,
                height = state.height,
                fps = state.fps,
                bitrateBps = state.bitrateKbps * 1000,
                useHevc = state.useHevc
            ) { pts, isKey, isHevc, bytes ->
                onEncodedVideo(pts, isKey, isHevc, bytes)
            }
            encoder = enc
            encoderSurface = enc.start()

            if (state.phoneSegmentation) {
                setupSegmenterLocked()
            }

            try {
                cameraManager.openCamera(state.cameraId, object : CameraDevice.StateCallback() {
                    override fun onOpened(camera: CameraDevice) {
                        synchronized(lock) {
                            cameraDevice = camera
                            startSessionLocked()
                        }
                    }

                    override fun onDisconnected(camera: CameraDevice) {
                        synchronized(lock) {
                            camera.close()
                            cameraDevice = null
                        }
                    }

                    override fun onError(camera: CameraDevice, error: Int) {
                        val msg = when (error) {
                            ERROR_CAMERA_IN_USE -> "Camera already in use by another Android app"
                            ERROR_MAX_CAMERAS_IN_USE -> "Maximum concurrent cameras in use"
                            ERROR_CAMERA_DISABLED -> "Camera disabled by device policy"
                            else -> "Camera2 device error ($error)"
                        }
                        onError("CAMERA_ERROR", msg)
                        synchronized(lock) {
                            camera.close()
                            cameraDevice = null
                        }
                    }
                }, bgHandler)
            } catch (se: SecurityException) {
                onError("CAMERA_PERMISSION_DENIED", "Android camera permission denied")
            } catch (e: Exception) {
                onError("CAMERA_OPEN_FAILED", e.message ?: "Failed to open camera")
            }
        }
    }

    private fun setupSegmenterLocked() {
        if (segmenter == null) {
            val opts = SelfieSegmenterOptions.Builder()
                .setDetectorMode(SelfieSegmenterOptions.STREAM_MODE)
                .build()
            segmenter = Segmentation.getClient(opts)
        }
        if (segImageReader == null) {
            segImageReader = ImageReader.newInstance(320, 180, android.graphics.ImageFormat.YUV_420_888, 2).apply {
                setOnImageAvailableListener({ reader ->
                    val img = reader.acquireLatestImage() ?: return@setOnImageAvailableListener
                    if (!state.phoneSegmentation || !segBusy.compareAndSet(false, true)) {
                        img.close()
                        return@setOnImageAvailableListener
                    }
                    val ptsUs = img.timestamp / 1000L
                    val input = InputImage.fromMediaImage(img, 0)
                    segmenter?.process(input)
                        ?.addOnSuccessListener(mlExecutor) { mask ->
                            val mw = mask.width
                            val mh = mask.height
                            val fb = mask.buffer
                            fb.rewind()
                            val bytes = ByteArray(mw * mh)
                            for (i in bytes.indices) {
                                val conf = fb.float.coerceIn(0f, 1f)
                                bytes[i] = (conf * 255f).roundToInt().toByte()
                            }
                            onSegMask(ptsUs, mw, mh, bytes)
                        }
                        ?.addOnCompleteListener {
                            img.close()
                            segBusy.set(false)
                        }
                        ?: run {
                            img.close()
                            segBusy.set(false)
                        }
                }, bgHandler)
            }
        }
    }

    private fun startSessionLocked() {
        val cam = cameraDevice ?: return
        val encSurf = encoderSurface ?: return
        try {
            captureSession?.close()
            captureSession = null

            val targets = mutableListOf(encSurf)
            previewSurface?.let { if (it.isValid) targets.add(it) }
            if (state.phoneSegmentation) {
                setupSegmenterLocked()
                segImageReader?.surface?.let { targets.add(it) }
            }

            val builder = cam.createCaptureRequest(CameraDevice.TEMPLATE_RECORD)
            targets.forEach { builder.addTarget(it) }
            requestBuilder = builder
            applyControlParameters(builder)

            val callback = object : CameraCaptureSession.StateCallback() {
                override fun onConfigured(session: CameraCaptureSession) {
                    synchronized(lock) {
                        captureSession = session
                        updateRepeatingRequestLocked()
                    }
                }

                override fun onConfigureFailed(session: CameraCaptureSession) {
                    onError("SESSION_CONFIG_FAILED", "Camera2 session configuration failed for ${state.width}x${state.height}@${state.fps}")
                }
            }

            if (Build.VERSION.SDK_INT >= 28) {
                val configs = targets.map { OutputConfiguration(it) }
                val sessCfg = SessionConfiguration(
                    SessionConfiguration.SESSION_REGULAR,
                    configs,
                    Executor { cmd -> bgHandler?.post(cmd) },
                    callback
                )
                cam.createCaptureSession(sessCfg)
            } else {
                @Suppress("DEPRECATION")
                cam.createCaptureSession(targets, callback, bgHandler)
            }
        } catch (e: Exception) {
            Log.e(TAG, "startSessionLocked error: ${e.message}")
        }
    }

    private fun applyControlParameters(builder: CaptureRequest.Builder) {
        val cc = activeCharacteristics ?: return
        val cap = cachedCapabilities.firstOrNull { it.id == state.cameraId }

        // FPS range
        val ranges = cc.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES)
        val bestRange = ranges?.filter { it.lower <= state.fps && it.upper >= state.fps }
            ?.minByOrNull { abs(it.upper - state.fps) + abs(it.lower - state.fps) }
            ?: Range(state.fps, state.fps)
        builder.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, bestRange)

        // Zoom
        val z = state.zoom.coerceIn(cap?.minZoom ?: 1.0f, cap?.maxZoom ?: 1.0f)
        if (Build.VERSION.SDK_INT >= 30) {
            builder.set(CaptureRequest.CONTROL_ZOOM_RATIO, z)
        } else {
            val activeArray = cc.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE)
            if (activeArray != null && z > 1.0f) {
                val cw = (activeArray.width() / z).toInt()
                val ch = (activeArray.height() / z).toInt()
                val dx = (activeArray.width() - cw) / 2
                val dy = (activeArray.height() - ch) / 2
                builder.set(CaptureRequest.SCALER_CROP_REGION, Rect(dx, dy, dx + cw, dy + ch))
            }
        }

        // Exposure
        if (state.aeMode == "manual" && cap?.supportsManualExposure == true) {
            builder.set(CaptureRequest.CONTROL_AE_MODE, CameraMetadata.CONTROL_AE_MODE_OFF)
            builder.set(CaptureRequest.SENSOR_SENSITIVITY, state.iso.coerceIn(cap.isoMin, cap.isoMax))
            builder.set(CaptureRequest.SENSOR_EXPOSURE_TIME, state.shutterNs.coerceIn(cap.shutterMinNs, cap.shutterMaxNs))
        } else {
            builder.set(CaptureRequest.CONTROL_AE_MODE, CameraMetadata.CONTROL_AE_MODE_ON)
            if (cap?.supportsExposureComp == true) {
                builder.set(CaptureRequest.CONTROL_AE_EXPOSURE_COMPENSATION, state.evIndex.coerceIn(cap.evMin, cap.evMax))
            }
            if (cap?.supportsAeLock == true) {
                builder.set(CaptureRequest.CONTROL_AE_LOCK, state.aeLock)
            }
        }

        // Focus
        when (state.afMode) {
            "manual" -> if (cap?.supportsManualFocus == true) {
                builder.set(CaptureRequest.CONTROL_AF_MODE, CameraMetadata.CONTROL_AF_MODE_OFF)
                builder.set(CaptureRequest.LENS_FOCUS_DISTANCE, state.focusDistance.coerceIn(0f, cap.minFocusDistance))
            }
            "auto" -> if (cap?.supportsAutoFocus == true) {
                builder.set(CaptureRequest.CONTROL_AF_MODE, CameraMetadata.CONTROL_AF_MODE_AUTO)
            }
            else -> if (cap?.supportsContinuousFocus == true) {
                builder.set(CaptureRequest.CONTROL_AF_MODE, CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_VIDEO)
            }
        }

        // White Balance
        if (state.wbMode == "manual" && cap?.supportsManualWb == true) {
            builder.set(CaptureRequest.CONTROL_AWB_MODE, CameraMetadata.CONTROL_AWB_MODE_OFF)
            builder.set(CaptureRequest.COLOR_CORRECTION_MODE, CameraMetadata.COLOR_CORRECTION_MODE_TRANSFORM_MATRIX)
            val normK = ((state.wbKelvin.coerceIn(2400, 8500) - 5500) / 3000f)
            val rGain = (1.65f + normK * 0.65f).coerceIn(0.8f, 3.2f)
            val bGain = (1.65f - normK * 0.65f).coerceIn(0.8f, 3.2f)
            val gGain = (1.0f - state.wbTint.coerceIn(-1f, 1f) * 0.25f).coerceIn(0.75f, 1.35f)
            builder.set(CaptureRequest.COLOR_CORRECTION_GAINS, RggbChannelVector(rGain, gGain, gGain, bGain))
        } else {
            val mode = when (state.wbMode) {
                "daylight" -> CameraMetadata.CONTROL_AWB_MODE_DAYLIGHT
                "cloudy" -> CameraMetadata.CONTROL_AWB_MODE_CLOUDY_DAYLIGHT
                "tungsten" -> CameraMetadata.CONTROL_AWB_MODE_INCANDESCENT
                "fluorescent" -> CameraMetadata.CONTROL_AWB_MODE_FLUORESCENT
                else -> CameraMetadata.CONTROL_AWB_MODE_AUTO
            }
            builder.set(CaptureRequest.CONTROL_AWB_MODE, mode)
        }

        // Torch
        if (cap?.supportsTorch == true) {
            builder.set(
                CaptureRequest.FLASH_MODE,
                if (state.torch) CameraMetadata.FLASH_MODE_TORCH else CameraMetadata.FLASH_MODE_OFF
            )
        }

        // HDR
        if (state.hdr && cap?.supportsHdr == true) {
            builder.set(CaptureRequest.CONTROL_MODE, CameraMetadata.CONTROL_MODE_USE_SCENE_MODE)
            builder.set(CaptureRequest.CONTROL_SCENE_MODE, CameraMetadata.CONTROL_SCENE_MODE_HDR)
        } else {
            builder.set(CaptureRequest.CONTROL_MODE, CameraMetadata.CONTROL_MODE_AUTO)
        }

        // Stabilization (OIS vs EIS)
        if (cap?.supportsOis == true) {
            builder.set(
                CaptureRequest.LENS_OPTICAL_STABILIZATION_MODE,
                if (state.stabilization == "ois") CameraMetadata.LENS_OPTICAL_STABILIZATION_MODE_ON
                else CameraMetadata.LENS_OPTICAL_STABILIZATION_MODE_OFF
            )
        }
        if (cap?.supportsEis == true) {
            builder.set(
                CaptureRequest.CONTROL_VIDEO_STABILIZATION_MODE,
                if (state.stabilization == "eis") CameraMetadata.CONTROL_VIDEO_STABILIZATION_MODE_ON
                else CameraMetadata.CONTROL_VIDEO_STABILIZATION_MODE_OFF
            )
        }

        // Face detection metadata
        if (state.faceDetect && cap?.supportsFaceDetection == true) {
            builder.set(CaptureRequest.STATISTICS_FACE_DETECT_MODE, CameraMetadata.STATISTICS_FACE_DETECT_MODE_SIMPLE)
        }
    }

    private fun updateRepeatingRequestLocked() {
        val session = captureSession ?: return
        val builder = requestBuilder ?: return
        try {
            applyControlParameters(builder)
            session.setRepeatingRequest(builder.build(), null, bgHandler)
        } catch (e: Exception) {
            Log.w(TAG, "setRepeatingRequest failed: ${e.message}")
        }
    }

    fun applyControlCommand(cmd: JSONObject) {
        val action = cmd.optString("cmd")
        synchronized(lock) {
            var needsRestart = false
            var needsSessionReconfig = false
            when (action) {
                "set_camera" -> {
                    val newId = cmd.optString("cameraId", state.cameraId)
                    if (newId != state.cameraId) {
                        state.cameraId = newId
                        needsRestart = true
                    }
                }
                "set_stream_format" -> {
                    val w = cmd.optInt("width", state.width)
                    val h = cmd.optInt("height", state.height)
                    val f = cmd.optInt("fps", state.fps)
                    val br = cmd.optInt("bitrateKbps", state.bitrateKbps)
                    val hevc = cmd.optBoolean("useHevc", state.useHevc)
                    if (w != state.width || h != state.height || f != state.fps || hevc != state.useHevc) {
                        state.width = w
                        state.height = h
                        state.fps = f
                        state.bitrateKbps = br
                        state.useHevc = hevc
                        needsRestart = true
                    } else if (br != state.bitrateKbps) {
                        state.bitrateKbps = br
                        encoder?.updateBitrate(br * 1000)
                    }
                }
                "set_bitrate" -> {
                    val br = cmd.optInt("bitrateKbps", state.bitrateKbps).coerceIn(500, 50_000)
                    state.bitrateKbps = br
                    encoder?.updateBitrate(br * 1000)
                }
                "request_keyframe" -> {
                    encoder?.requestKeyFrame()
                }
                "set_zoom" -> {
                    state.zoom = cmd.optDouble("zoom", state.zoom.toDouble()).toFloat()
                    updateRepeatingRequestLocked()
                }
                "set_exposure" -> {
                    state.aeMode = cmd.optString("aeMode", state.aeMode)
                    state.aeLock = cmd.optBoolean("aeLock", state.aeLock)
                    state.evIndex = cmd.optInt("evIndex", state.evIndex)
                    state.iso = cmd.optInt("iso", state.iso)
                    state.shutterNs = cmd.optLong("shutterNs", state.shutterNs)
                    updateRepeatingRequestLocked()
                }
                "set_focus" -> {
                    state.afMode = cmd.optString("afMode", state.afMode)
                    state.focusDistance = cmd.optDouble("focusDistance", state.focusDistance.toDouble()).toFloat()
                    updateRepeatingRequestLocked()
                }
                "tap_to_focus" -> {
                    val nx = cmd.optDouble("x", 0.5).toFloat().coerceIn(0f, 1f)
                    val ny = cmd.optDouble("y", 0.5).toFloat().coerceIn(0f, 1f)
                    triggerTapFocusLocked(nx, ny)
                }
                "set_white_balance" -> {
                    state.wbMode = cmd.optString("wbMode", state.wbMode)
                    state.wbKelvin = cmd.optInt("kelvin", state.wbKelvin)
                    state.wbTint = cmd.optDouble("tint", state.wbTint.toDouble()).toFloat()
                    updateRepeatingRequestLocked()
                }
                "set_extras" -> {
                    state.torch = cmd.optBoolean("torch", state.torch)
                    state.hdr = cmd.optBoolean("hdr", state.hdr)
                    state.stabilization = cmd.optString("stabilization", state.stabilization)
                    state.faceDetect = cmd.optBoolean("faceDetect", state.faceDetect)
                    updateRepeatingRequestLocked()
                }
                "set_phone_segmentation" -> {
                    val en = cmd.optBoolean("enabled", false)
                    if (en != state.phoneSegmentation) {
                        state.phoneSegmentation = en
                        needsSessionReconfig = true
                    }
                }
            }
            if (needsRestart) {
                startStream(state.cameraId, state.width, state.height, state.fps)
            } else if (needsSessionReconfig) {
                startSessionLocked()
            }
        }
    }

    private fun triggerTapFocusLocked(nx: Float, ny: Float) {
        val cc = activeCharacteristics ?: return
        val session = captureSession ?: return
        val builder = requestBuilder ?: return
        val activeArray = cc.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE) ?: return

        val cx = (nx * activeArray.width()).toInt()
        val cy = (ny * activeArray.height()).toInt()
        val half = (activeArray.width() * 0.08f).toInt().coerceAtLeast(40)
        val rect = Rect(
            (cx - half).coerceAtLeast(0),
            (cy - half).coerceAtLeast(0),
            (cx + half).coerceAtMost(activeArray.width()),
            (cy + half).coerceAtMost(activeArray.height())
        )
        val region = arrayOf(MeteringRectangle(rect, MeteringRectangle.METERING_WEIGHT_MAX))
        state.afMode = "auto"
        applyControlParameters(builder)
        if ((cc.get(CameraCharacteristics.CONTROL_MAX_REGIONS_AF) ?: 0) > 0) {
            builder.set(CaptureRequest.CONTROL_AF_REGIONS, region)
        }
        if ((cc.get(CameraCharacteristics.CONTROL_MAX_REGIONS_AE) ?: 0) > 0) {
            builder.set(CaptureRequest.CONTROL_AE_REGIONS, region)
        }
        try {
            builder.set(CaptureRequest.CONTROL_AF_TRIGGER, CameraMetadata.CONTROL_AF_TRIGGER_START)
            session.capture(builder.build(), null, bgHandler)
            builder.set(CaptureRequest.CONTROL_AF_TRIGGER, CameraMetadata.CONTROL_AF_TRIGGER_IDLE)
            session.setRepeatingRequest(builder.build(), null, bgHandler)
        } catch (_: Exception) {
        }
    }

    fun stopStream() {
        synchronized(lock) {
            stopStreamLocked()
        }
    }

    private fun stopStreamLocked() {
        try {
            captureSession?.stopRepeating()
        } catch (_: Exception) {
        }
        try {
            captureSession?.close()
        } catch (_: Exception) {
        }
        captureSession = null
        requestBuilder = null
        try {
            cameraDevice?.close()
        } catch (_: Exception) {
        }
        cameraDevice = null
        encoder?.stop()
        encoder = null
        encoderSurface = null
        segImageReader?.close()
        segImageReader = null
    }

    private fun ensureBgThread() {
        if (bgThread == null) {
            bgThread = HandlerThread("SamcamCamera2Bg").apply { start() }
            bgHandler = Handler(bgThread!!.looper)
        }
    }
}
