package com.samcam.server;

import android.content.Context;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.hardware.camera2.CameraCaptureSession;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraDevice;
import android.hardware.camera2.CameraManager;
import android.hardware.camera2.CameraMetadata;
import android.hardware.camera2.CaptureRequest;
import android.hardware.camera2.params.MeteringRectangle;
import android.hardware.camera2.params.OutputConfiguration;
import android.hardware.camera2.params.RggbChannelVector;
import android.hardware.camera2.params.SessionConfiguration;
import android.hardware.camera2.params.StreamConfigurationMap;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Range;
import android.util.Rational;
import android.util.Size;
import android.util.SizeF;
import android.view.Surface;

import org.json.JSONObject;

import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.Executor;

public final class CameraEngine {
    public interface VideoCallback {
        void onFrame(long ptsUs, boolean isKey, boolean isHevc, byte[] data);
    }

    public interface ErrorCallback {
        void onError(String code, String message);
    }

    public static final class RuntimeState {
        public String cameraId = "0";
        public int width = 1920;
        public int height = 1080;
        public int fps = 30;
        public int bitrateKbps = 8000;
        public boolean useHevc = false;
        public float zoom = 1.0f;
        public String aeMode = "auto";
        public boolean aeLock = false;
        public int evIndex = 0;
        public int iso = 400;
        public long shutterNs = 16_666_666L;
        public String afMode = "continuous";
        public float focusDistance = 0.0f;
        public String wbMode = "auto";
        public int wbKelvin = 5500;
        public float wbTint = 0.0f;
        public boolean torch = false;
        public boolean hdr = false;
        public String stabilization = "off";
        public boolean faceDetect = false;
    }

    private static final int[][] CANDIDATE_SIZES = {
        {3840, 2160},
        {2560, 1440},
        {1920, 1080},
        {1280, 720},
        {854, 480},
        {640, 480}
    };
    private static final int[] CANDIDATE_FPS = {24, 25, 30, 50, 60};

    public final RuntimeState state = new RuntimeState();
    private final CameraManager cameraManager;
    private final VideoCallback videoCallback;
    private final ErrorCallback errorCallback;
    private final Object lock = new Object();

    private HandlerThread bgThread;
    private Handler bgHandler;
    private CameraDevice cameraDevice;
    private CameraCaptureSession captureSession;
    private CaptureRequest.Builder requestBuilder;
    private HardwareVideoEncoder encoder;
    private Surface encoderSurface;
    private CameraCharacteristics activeCharacteristics;
    private List<CameraCapability> cachedCapabilities = Collections.emptyList();
    private long sessionGeneration = 0;

    public CameraEngine(Context context, VideoCallback videoCallback, ErrorCallback errorCallback) {
        this.cameraManager = (CameraManager) context.getSystemService(Context.CAMERA_SERVICE);
        this.videoCallback = videoCallback;
        this.errorCallback = errorCallback;
    }

    public List<CameraCapability> inspectAllCameras() {
        List<CameraCapability> out = new ArrayList<>();
        if (cameraManager == null) return out;

        boolean hevcSupported = HardwareVideoEncoder.isHevcHardwareSupported();
        Set<String> seenIds = new LinkedHashSet<>();

        try {
            String[] logicalIds = cameraManager.getCameraIdList();
            for (String id : logicalIds) {
                CameraCapability cap = buildCapability(id, null, hevcSupported, seenIds);
                if (cap != null) {
                    out.add(cap);
                    for (String pid : cap.physicalIds) {
                        CameraCapability pcap = buildCapability(pid, id, hevcSupported, seenIds);
                        if (pcap != null) out.add(pcap);
                    }
                }
            }
        } catch (Throwable ignored) {}

        // Also probe hidden physical numeric IDs (0..9) exposed on OEM Camera2 HALs (e.g., ultra-wide/tele)
        for (int i = 0; i <= 9; i++) {
            String probeId = Integer.toString(i);
            if (seenIds.contains(probeId)) continue;
            CameraCapability cap = buildCapability(probeId, "0", hevcSupported, seenIds);
            if (cap != null) {
                out.add(cap);
            }
        }

        synchronized (lock) {
            cachedCapabilities = out;
        }
        return out;
    }

    private CameraCapability buildCapability(
        String camId,
        String logicalParent,
        boolean hevcSupported,
        Set<String> seenIds
    ) {
        if (!seenIds.add(camId)) return null;
        try {
            CameraCharacteristics cc = cameraManager.getCameraCharacteristics(camId);
            Integer facingObj = cc.get(CameraCharacteristics.LENS_FACING);
            int facingCode = facingObj != null ? facingObj : CameraCharacteristics.LENS_FACING_BACK;
            String facingStr;
            if (facingCode == CameraCharacteristics.LENS_FACING_FRONT) facingStr = "front";
            else if (facingCode == CameraCharacteristics.LENS_FACING_EXTERNAL) facingStr = "external";
            else facingStr = "back";

            float[] focalLengths = cc.get(CameraCharacteristics.LENS_INFO_AVAILABLE_FOCAL_LENGTHS);
            float focal = (focalLengths != null && focalLengths.length > 0) ? focalLengths[0] : 4.0f;

            SizeF sensorSize = cc.get(CameraCharacteristics.SENSOR_INFO_PHYSICAL_SIZE);
            float fovFocal35 = (sensorSize != null && sensorSize.getWidth() > 0f)
                ? focal * (36.0f / sensorSize.getWidth())
                : focal * 6.5f;

            String lensType;
            if (facingCode == CameraCharacteristics.LENS_FACING_FRONT) lensType = "front";
            else if (facingCode == CameraCharacteristics.LENS_FACING_EXTERNAL) lensType = "external";
            else if (fovFocal35 < 20.5f) lensType = "ultrawide";
            else if (fovFocal35 > 44.0f) lensType = "telephoto";
            else lensType = "wide";

            String focalFmt = String.format(Locale.US, "%.1f", focal);
            String label;
            if (facingCode == CameraCharacteristics.LENS_FACING_FRONT) {
                label = "Front Camera (" + focalFmt + "mm)";
            } else if (logicalParent != null && "ultrawide".equals(lensType)) {
                label = "Rear Ultra-Wide (" + focalFmt + "mm)";
            } else if (logicalParent != null && "telephoto".equals(lensType)) {
                label = "Rear Telephoto (" + focalFmt + "mm)";
            } else if (logicalParent != null && "wide".equals(lensType)) {
                label = "Rear Wide Main (" + focalFmt + "mm)";
            } else if ("ultrawide".equals(lensType)) {
                label = "Rear Ultra-Wide (" + focalFmt + "mm)";
            } else if ("telephoto".equals(lensType)) {
                label = "Rear Telephoto (" + focalFmt + "mm)";
            } else {
                label = "Rear Main Camera (" + focalFmt + "mm)";
            }

            StreamConfigurationMap map = cc.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP);
            Size[] hwSizes = map != null ? map.getOutputSizes(SurfaceTexture.class) : null;
            List<String> supportedRes = new ArrayList<>();
            if (hwSizes != null) {
                for (int[] c : CANDIDATE_SIZES) {
                    for (Size s : hwSizes) {
                        if (s.getWidth() == c[0] && s.getHeight() == c[1]) {
                            supportedRes.add(c[0] + "x" + c[1]);
                            break;
                        }
                    }
                }
                if (supportedRes.isEmpty()) {
                    List<Size> fallbackList = new ArrayList<>();
                    for (Size s : hwSizes) {
                        if (s.getWidth() >= 640 && s.getHeight() >= 480) fallbackList.add(s);
                    }
                    fallbackList.sort((a, b) -> Integer.compare(b.getWidth() * b.getHeight(), a.getWidth() * a.getHeight()));
                    for (int k = 0; k < Math.min(4, fallbackList.size()); k++) {
                        Size s = fallbackList.get(k);
                        supportedRes.add(s.getWidth() + "x" + s.getHeight());
                    }
                }
            }
            if (supportedRes.isEmpty()) {
                supportedRes.add("1280x720");
            }

            Range<Integer>[] fpsRanges = cc.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES);
            List<Integer> supportedFps = new ArrayList<>();
            if (fpsRanges != null) {
                for (int f : CANDIDATE_FPS) {
                    for (Range<Integer> r : fpsRanges) {
                        if (r.getLower() <= f && r.getUpper() >= f) {
                            supportedFps.add(f);
                            break;
                        }
                    }
                }
            }
            if (supportedFps.isEmpty()) supportedFps.add(30);

            float minZ = 1.0f;
            float maxZ = 1.0f;
            if (Build.VERSION.SDK_INT >= 30) {
                Range<Float> zRange = cc.get(CameraCharacteristics.CONTROL_ZOOM_RATIO_RANGE);
                if (zRange != null) {
                    minZ = zRange.getLower();
                    maxZ = zRange.getUpper();
                }
            }
            if (maxZ <= 1.0f) {
                Float maxDz = cc.get(CameraCharacteristics.SCALER_AVAILABLE_MAX_DIGITAL_ZOOM);
                if (maxDz != null) maxZ = maxDz;
            }

            Range<Integer> evRange = cc.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_RANGE);
            Rational evStepRat = cc.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_STEP);
            float evStep = evStepRat != null ? evStepRat.floatValue() : 0.1f;

            Range<Integer> isoRange = cc.get(CameraCharacteristics.SENSOR_INFO_SENSITIVITY_RANGE);
            Range<Long> expRange = cc.get(CameraCharacteristics.SENSOR_INFO_EXPOSURE_TIME_RANGE);
            int[] aeModes = cc.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_MODES);
            int[] afModes = cc.get(CameraCharacteristics.CONTROL_AF_AVAILABLE_MODES);
            Float minFocusObj = cc.get(CameraCharacteristics.LENS_INFO_MINIMUM_FOCUS_DISTANCE);
            float minFocus = minFocusObj != null ? minFocusObj : 0.0f;
            int[] awbModes = cc.get(CameraCharacteristics.CONTROL_AWB_AVAILABLE_MODES);
            int[] oisModes = cc.get(CameraCharacteristics.LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION);
            int[] eisModes = cc.get(CameraCharacteristics.CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES);
            int[] sceneModes = cc.get(CameraCharacteristics.CONTROL_AVAILABLE_SCENE_MODES);
            int[] faceModes = cc.get(CameraCharacteristics.STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES);
            int[] caps = cc.get(CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES);

            List<String> wbLabels = new ArrayList<>();
            if (containsInt(awbModes, CameraMetadata.CONTROL_AWB_MODE_AUTO)) wbLabels.add("auto");
            if (containsInt(awbModes, CameraMetadata.CONTROL_AWB_MODE_DAYLIGHT)) wbLabels.add("daylight");
            if (containsInt(awbModes, CameraMetadata.CONTROL_AWB_MODE_CLOUDY_DAYLIGHT)) wbLabels.add("cloudy");
            if (containsInt(awbModes, CameraMetadata.CONTROL_AWB_MODE_INCANDESCENT)) wbLabels.add("tungsten");
            if (containsInt(awbModes, CameraMetadata.CONTROL_AWB_MODE_FLUORESCENT)) wbLabels.add("fluorescent");

            boolean manualSensor = containsInt(caps, CameraMetadata.REQUEST_AVAILABLE_CAPABILITIES_MANUAL_SENSOR);
            boolean manualPost = containsInt(caps, CameraMetadata.REQUEST_AVAILABLE_CAPABILITIES_MANUAL_POST_PROCESSING);
            boolean isLogical = containsInt(caps, CameraMetadata.REQUEST_AVAILABLE_CAPABILITIES_LOGICAL_MULTI_CAMERA);
            List<String> physIds = new ArrayList<>();
            if (Build.VERSION.SDK_INT >= 28 && isLogical) {
                try {
                    physIds.addAll(cc.getPhysicalCameraIds());
                } catch (Throwable ignored) {}
            }

            CameraCapability cap = new CameraCapability();
            cap.id = camId;
            cap.label = label;
            cap.lensType = lensType;
            cap.facing = facingStr;
            cap.focalLengthMm = focal;
            cap.isLogicalMultiCam = isLogical;
            cap.physicalIds = physIds;
            cap.resolutions = supportedRes;
            cap.fpsOptions = supportedFps;
            cap.supportsHevc = hevcSupported;
            cap.minZoom = minZ;
            cap.maxZoom = maxZ;
            cap.supportsExposureComp = evRange != null && (evRange.getLower() < 0 || evRange.getUpper() > 0);
            cap.evMin = evRange != null ? evRange.getLower() : 0;
            cap.evMax = evRange != null ? evRange.getUpper() : 0;
            cap.evStep = evStep;
            cap.supportsManualExposure = manualSensor && containsInt(aeModes, CameraMetadata.CONTROL_AE_MODE_OFF) && isoRange != null;
            cap.isoMin = isoRange != null ? isoRange.getLower() : 100;
            cap.isoMax = isoRange != null ? isoRange.getUpper() : 3200;
            cap.shutterMinNs = expRange != null ? expRange.getLower() : 100_000L;
            cap.shutterMaxNs = expRange != null ? expRange.getUpper() : 33_333_333L;
            cap.supportsAeLock = Boolean.TRUE.equals(cc.get(CameraCharacteristics.CONTROL_AE_LOCK_AVAILABLE));
            cap.supportsAutoFocus = containsInt(afModes, CameraMetadata.CONTROL_AF_MODE_AUTO);
            cap.supportsContinuousFocus = containsInt(afModes, CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_VIDEO);
            cap.supportsManualFocus = containsInt(afModes, CameraMetadata.CONTROL_AF_MODE_OFF) && minFocus > 0f;
            cap.minFocusDistance = minFocus;
            cap.wbModes = wbLabels;
            cap.supportsManualWb = manualPost;
            cap.supportsTorch = Boolean.TRUE.equals(cc.get(CameraCharacteristics.FLASH_INFO_AVAILABLE));
            cap.supportsHdr = containsInt(sceneModes, CameraMetadata.CONTROL_SCENE_MODE_HDR);
            cap.supportsOis = containsInt(oisModes, CameraMetadata.LENS_OPTICAL_STABILIZATION_MODE_ON);
            cap.supportsEis = containsInt(eisModes, CameraMetadata.CONTROL_VIDEO_STABILIZATION_MODE_ON);
            boolean hasFace = false;
            if (faceModes != null) {
                for (int fm : faceModes) {
                    if (fm != CameraMetadata.STATISTICS_FACE_DETECT_MODE_OFF) { hasFace = true; break; }
                }
            }
            cap.supportsFaceDetection = hasFace;
            return cap;
        } catch (Throwable t) {
            return null;
        }
    }

    private static boolean containsInt(int[] arr, int target) {
        if (arr == null) return false;
        for (int v : arr) {
            if (v == target) return true;
        }
        return false;
    }

    public boolean startStream(String camId, int width, int height, int fps) {
        synchronized (lock) {
            stopStreamLocked();
            ensureBgThread();
            if (cameraManager == null) {
                errorCallback.onError("NO_CAMERA", "CameraManager unavailable on device");
                return false;
            }
            if (cachedCapabilities.isEmpty()) {
                inspectAllCameras();
            }
            CameraCapability cap = findCap(camId);
            if (cap == null && !cachedCapabilities.isEmpty()) {
                cap = cachedCapabilities.get(0);
            }
            if (cap == null) {
                errorCallback.onError("NO_CAMERA", "No accessible Camera2 sensors found on device");
                return false;
            }

            state.cameraId = cap.id;
            String targetRes = width + "x" + height;
            if (cap.resolutions.contains(targetRes)) {
                state.width = width;
                state.height = height;
            } else {
                String fallback = cap.resolutions.contains("1280x720")
                    ? "1280x720"
                    : cap.resolutions.get(0);
                String[] parts = fallback.split("x");
                state.width = Integer.parseInt(parts[0]);
                state.height = Integer.parseInt(parts[1]);
            }
            state.fps = cap.fpsOptions.contains(fps) ? fps : cap.fpsOptions.get(0);

            try {
                activeCharacteristics = cameraManager.getCameraCharacteristics(state.cameraId);
                HardwareVideoEncoder enc = new HardwareVideoEncoder(
                    state.width,
                    state.height,
                    state.fps,
                    state.bitrateKbps * 1000,
                    state.useHevc,
                    videoCallback::onFrame
                );
                Surface surf = enc.start();
                encoder = enc;
                encoderSurface = surf;

                final long gen = ++sessionGeneration;
                cameraManager.openCamera(state.cameraId, new CameraDevice.StateCallback() {
                    @Override
                    public void onOpened(CameraDevice camera) {
                        synchronized (lock) {
                            if (gen != sessionGeneration) {
                                try { camera.close(); } catch (Throwable ignored) {}
                                return;
                            }
                            cameraDevice = camera;
                            startSessionLocked(gen);
                        }
                    }

                    @Override
                    public void onDisconnected(CameraDevice camera) {
                        synchronized (lock) {
                            try { camera.close(); } catch (Throwable ignored) {}
                            if (gen == sessionGeneration) cameraDevice = null;
                        }
                    }

                    @Override
                    public void onError(CameraDevice camera, int error) {
                        try { camera.close(); } catch (Throwable ignored) {}
                        synchronized (lock) {
                            if (gen != sessionGeneration) return;
                            cameraDevice = null;
                        }
                        String msg;
                        if (error == ERROR_CAMERA_IN_USE) msg = "Camera already in use by another Android app";
                        else if (error == ERROR_MAX_CAMERAS_IN_USE) msg = "Maximum concurrent cameras in use";
                        else if (error == ERROR_CAMERA_DISABLED) msg = "Camera disabled by device policy or privacy switch";
                        else msg = "Camera2 device error (" + error + ")";
                        errorCallback.onError("CAMERA_ERROR", msg);
                    }
                }, bgHandler);
                return true;
            } catch (SecurityException se) {
                stopStreamLocked();
                errorCallback.onError("CAMERA_PERMISSION_DENIED", "Android ROM denied Camera2 access to shell: " + se.getMessage());
                return false;
            } catch (Throwable t) {
                stopStreamLocked();
                errorCallback.onError("CAMERA_OPEN_FAILED", t.getMessage() != null ? t.getMessage() : "Failed opening camera");
                return false;
            }
        }
    }

    private void startSessionLocked(long gen) {
        CameraDevice cam = cameraDevice;
        Surface surf = encoderSurface;
        if (cam == null || surf == null || gen != sessionGeneration) return;
        try {
            if (captureSession != null) {
                try { captureSession.close(); } catch (Throwable ignored) {}
                captureSession = null;
            }

            CaptureRequest.Builder builder = cam.createCaptureRequest(CameraDevice.TEMPLATE_RECORD);
            builder.addTarget(surf);
            requestBuilder = builder;
            applyControlParametersLocked(builder);

            CameraCaptureSession.StateCallback cb = new CameraCaptureSession.StateCallback() {
                @Override
                public void onConfigured(CameraCaptureSession session) {
                    synchronized (lock) {
                        if (gen != sessionGeneration) {
                            try { session.close(); } catch (Throwable ignored) {}
                            return;
                        }
                        captureSession = session;
                        updateRepeatingRequestLocked();
                    }
                }

                @Override
                public void onConfigureFailed(CameraCaptureSession session) {
                    synchronized (lock) {
                        if (gen != sessionGeneration) return;
                    }
                    errorCallback.onError("SESSION_CONFIG_FAILED",
                        "Camera2 session configuration failed for " + state.width + "x" + state.height + "@" + state.fps);
                }
            };

            if (Build.VERSION.SDK_INT >= 28) {
                List<OutputConfiguration> cfgs = Collections.singletonList(new OutputConfiguration(surf));
                Executor exec = cmd -> {
                    Handler h = bgHandler;
                    if (h != null) h.post(cmd);
                };
                cam.createCaptureSession(new SessionConfiguration(SessionConfiguration.SESSION_REGULAR, cfgs, exec, cb));
            } else {
                cam.createCaptureSession(Collections.singletonList(surf), cb, bgHandler);
            }
        } catch (Throwable t) {
            errorCallback.onError("SESSION_CONFIG_FAILED", t.getMessage() != null ? t.getMessage() : "CaptureSession failed");
        }
    }

    private CameraCapability findCap(String camId) {
        for (CameraCapability c : cachedCapabilities) {
            if (c.id.equals(camId)) return c;
        }
        return null;
    }

    private void applyControlParametersLocked(CaptureRequest.Builder builder) {
        CameraCharacteristics cc = activeCharacteristics;
        if (cc == null) return;
        CameraCapability cap = findCap(state.cameraId);

        Range<Integer>[] ranges = cc.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES);
        Range<Integer> bestRange = new Range<>(state.fps, state.fps);
        if (ranges != null) {
            Range<Integer> exact = null;
            for (Range<Integer> r : ranges) {
                if (r.getLower() == state.fps && r.getUpper() == state.fps) {
                    exact = r;
                    break;
                }
            }
            if (exact != null) {
                bestRange = exact;
            } else {
                int bestLower = -1;
                int bestSpan = Integer.MAX_VALUE;
                for (Range<Integer> r : ranges) {
                    if (r.getLower() <= state.fps && r.getUpper() >= state.fps) {
                        int span = r.getUpper() - r.getLower();
                        if (r.getLower() > bestLower || (r.getLower() == bestLower && span < bestSpan)) {
                            bestLower = r.getLower();
                            bestSpan = span;
                            bestRange = r;
                        }
                    }
                }
            }
        }
        builder.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, bestRange);
        long frameDurationNs = 1_000_000_000L / Math.max(1, state.fps);
        builder.set(CaptureRequest.SENSOR_FRAME_DURATION, frameDurationNs);

        float minZ = cap != null ? cap.minZoom : 1.0f;
        float maxZ = cap != null ? cap.maxZoom : 1.0f;
        float z = Math.max(minZ, Math.min(maxZ, state.zoom));
        if (Build.VERSION.SDK_INT >= 30) {
            builder.set(CaptureRequest.CONTROL_ZOOM_RATIO, z);
        } else if (z > 1.0f) {
            Rect aa = cc.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE);
            if (aa != null) {
                int cw = (int) (aa.width() / z);
                int ch = (int) (aa.height() / z);
                int dx = (aa.width() - cw) / 2;
                int dy = (aa.height() - ch) / 2;
                builder.set(CaptureRequest.SCALER_CROP_REGION, new Rect(dx, dy, dx + cw, dy + ch));
            }
        }

        if ("manual".equals(state.aeMode) && cap != null && cap.supportsManualExposure) {
            builder.set(CaptureRequest.CONTROL_AE_MODE, CameraMetadata.CONTROL_AE_MODE_OFF);
            builder.set(CaptureRequest.SENSOR_SENSITIVITY, Math.max(cap.isoMin, Math.min(cap.isoMax, state.iso)));
            long maxExpNs = Math.min(cap.shutterMaxNs, frameDurationNs);
            builder.set(CaptureRequest.SENSOR_EXPOSURE_TIME, Math.max(cap.shutterMinNs, Math.min(maxExpNs, state.shutterNs)));
        } else {
            builder.set(CaptureRequest.CONTROL_AE_MODE, CameraMetadata.CONTROL_AE_MODE_ON);
            if (cap != null && cap.supportsExposureComp) {
                builder.set(CaptureRequest.CONTROL_AE_EXPOSURE_COMPENSATION, Math.max(cap.evMin, Math.min(cap.evMax, state.evIndex)));
            }
            if (cap != null && cap.supportsAeLock) {
                builder.set(CaptureRequest.CONTROL_AE_LOCK, state.aeLock);
            }
        }

        if ("manual".equals(state.afMode) && cap != null && cap.supportsManualFocus) {
            builder.set(CaptureRequest.CONTROL_AF_MODE, CameraMetadata.CONTROL_AF_MODE_OFF);
            builder.set(CaptureRequest.LENS_FOCUS_DISTANCE, Math.max(0f, Math.min(cap.minFocusDistance, state.focusDistance)));
        } else if ("auto".equals(state.afMode) && cap != null && cap.supportsAutoFocus) {
            builder.set(CaptureRequest.CONTROL_AF_MODE, CameraMetadata.CONTROL_AF_MODE_AUTO);
        } else if (cap != null && cap.supportsContinuousFocus) {
            builder.set(CaptureRequest.CONTROL_AF_MODE, CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_VIDEO);
        }

        if ("manual".equals(state.wbMode) && cap != null && cap.supportsManualWb) {
            builder.set(CaptureRequest.CONTROL_AWB_MODE, CameraMetadata.CONTROL_AWB_MODE_OFF);
            builder.set(CaptureRequest.COLOR_CORRECTION_MODE, CameraMetadata.COLOR_CORRECTION_MODE_TRANSFORM_MATRIX);
            float normK = (Math.max(2400, Math.min(8500, state.wbKelvin)) - 5500) / 3000f;
            float rGain = Math.max(0.8f, Math.min(3.2f, 1.65f + normK * 0.65f));
            float bGain = Math.max(0.8f, Math.min(3.2f, 1.65f - normK * 0.65f));
            float gGain = Math.max(0.75f, Math.min(1.35f, 1.0f - Math.max(-1f, Math.min(1f, state.wbTint)) * 0.25f));
            builder.set(CaptureRequest.COLOR_CORRECTION_GAINS, new RggbChannelVector(rGain, gGain, gGain, bGain));
        } else {
            int awb;
            if ("daylight".equals(state.wbMode)) awb = CameraMetadata.CONTROL_AWB_MODE_DAYLIGHT;
            else if ("cloudy".equals(state.wbMode)) awb = CameraMetadata.CONTROL_AWB_MODE_CLOUDY_DAYLIGHT;
            else if ("tungsten".equals(state.wbMode)) awb = CameraMetadata.CONTROL_AWB_MODE_INCANDESCENT;
            else if ("fluorescent".equals(state.wbMode)) awb = CameraMetadata.CONTROL_AWB_MODE_FLUORESCENT;
            else awb = CameraMetadata.CONTROL_AWB_MODE_AUTO;
            builder.set(CaptureRequest.CONTROL_AWB_MODE, awb);
        }

        if (cap != null && cap.supportsTorch) {
            builder.set(CaptureRequest.FLASH_MODE, state.torch ? CameraMetadata.FLASH_MODE_TORCH : CameraMetadata.FLASH_MODE_OFF);
        }

        if (state.hdr && cap != null && cap.supportsHdr) {
            builder.set(CaptureRequest.CONTROL_MODE, CameraMetadata.CONTROL_MODE_USE_SCENE_MODE);
            builder.set(CaptureRequest.CONTROL_SCENE_MODE, CameraMetadata.CONTROL_SCENE_MODE_HDR);
        } else {
            builder.set(CaptureRequest.CONTROL_MODE, CameraMetadata.CONTROL_MODE_AUTO);
        }

        if (cap != null && cap.supportsOis) {
            builder.set(CaptureRequest.LENS_OPTICAL_STABILIZATION_MODE,
                "ois".equals(state.stabilization) ? CameraMetadata.LENS_OPTICAL_STABILIZATION_MODE_ON : CameraMetadata.LENS_OPTICAL_STABILIZATION_MODE_OFF);
        }
        if (cap != null && cap.supportsEis) {
            builder.set(CaptureRequest.CONTROL_VIDEO_STABILIZATION_MODE,
                "eis".equals(state.stabilization) ? CameraMetadata.CONTROL_VIDEO_STABILIZATION_MODE_ON : CameraMetadata.CONTROL_VIDEO_STABILIZATION_MODE_OFF);
        }

        builder.set(CaptureRequest.NOISE_REDUCTION_MODE, CameraMetadata.NOISE_REDUCTION_MODE_FAST);
        builder.set(CaptureRequest.EDGE_MODE, CameraMetadata.EDGE_MODE_FAST);
        builder.set(CaptureRequest.COLOR_CORRECTION_ABERRATION_MODE, CameraMetadata.COLOR_CORRECTION_ABERRATION_MODE_OFF);

        if (state.faceDetect && state.fps < 60 && cap != null && cap.supportsFaceDetection) {
            builder.set(CaptureRequest.STATISTICS_FACE_DETECT_MODE, CameraMetadata.STATISTICS_FACE_DETECT_MODE_SIMPLE);
        } else {
            builder.set(CaptureRequest.STATISTICS_FACE_DETECT_MODE, CameraMetadata.STATISTICS_FACE_DETECT_MODE_OFF);
        }
    }

    private void updateRepeatingRequestLocked() {
        if (captureSession == null || requestBuilder == null) return;
        try {
            applyControlParametersLocked(requestBuilder);
            captureSession.setRepeatingRequest(requestBuilder.build(), null, bgHandler);
        } catch (Throwable ignored) {}
    }

    public void applyControlCommand(JSONObject cmd) {
        String action = cmd.optString("cmd", "");
        synchronized (lock) {
            boolean needsRestart = false;
            switch (action) {
                case "set_camera": {
                    String newId = cmd.optString("cameraId", state.cameraId);
                    if (!newId.equals(state.cameraId)) {
                        state.cameraId = newId;
                        needsRestart = true;
                    }
                    break;
                }
                case "set_stream_format": {
                    int w = cmd.optInt("width", state.width);
                    int h = cmd.optInt("height", state.height);
                    int f = cmd.optInt("fps", state.fps);
                    int br = cmd.optInt("bitrateKbps", state.bitrateKbps);
                    boolean hevc = cmd.optBoolean("useHevc", state.useHevc);
                    if (w != state.width || h != state.height || f != state.fps || hevc != state.useHevc) {
                        state.width = w;
                        state.height = h;
                        state.fps = f;
                        state.bitrateKbps = br;
                        state.useHevc = hevc;
                        needsRestart = true;
                    } else if (br != state.bitrateKbps) {
                        state.bitrateKbps = br;
                        if (encoder != null) encoder.updateBitrate(br * 1000);
                    }
                    break;
                }
                case "set_bitrate": {
                    int br = Math.max(500, Math.min(50_000, cmd.optInt("bitrateKbps", state.bitrateKbps)));
                    state.bitrateKbps = br;
                    if (encoder != null) encoder.updateBitrate(br * 1000);
                    break;
                }
                case "request_keyframe": {
                    if (encoder != null) encoder.requestKeyFrame();
                    break;
                }
                case "set_zoom": {
                    state.zoom = (float) cmd.optDouble("zoom", state.zoom);
                    updateRepeatingRequestLocked();
                    break;
                }
                case "set_exposure": {
                    state.aeMode = cmd.optString("aeMode", state.aeMode);
                    state.aeLock = cmd.optBoolean("aeLock", state.aeLock);
                    state.evIndex = cmd.optInt("evIndex", state.evIndex);
                    state.iso = cmd.optInt("iso", state.iso);
                    state.shutterNs = cmd.optLong("shutterNs", state.shutterNs);
                    updateRepeatingRequestLocked();
                    break;
                }
                case "set_focus": {
                    state.afMode = cmd.optString("afMode", state.afMode);
                    state.focusDistance = (float) cmd.optDouble("focusDistance", state.focusDistance);
                    updateRepeatingRequestLocked();
                    break;
                }
                case "tap_to_focus": {
                    float nx = (float) Math.max(0.0, Math.min(1.0, cmd.optDouble("x", 0.5)));
                    float ny = (float) Math.max(0.0, Math.min(1.0, cmd.optDouble("y", 0.5)));
                    triggerTapFocusLocked(nx, ny);
                    break;
                }
                case "set_white_balance": {
                    state.wbMode = cmd.optString("wbMode", state.wbMode);
                    state.wbKelvin = cmd.optInt("kelvin", state.wbKelvin);
                    state.wbTint = (float) cmd.optDouble("tint", state.wbTint);
                    updateRepeatingRequestLocked();
                    break;
                }
                case "set_extras": {
                    state.torch = cmd.optBoolean("torch", state.torch);
                    state.hdr = cmd.optBoolean("hdr", state.hdr);
                    state.stabilization = cmd.optString("stabilization", state.stabilization);
                    state.faceDetect = cmd.optBoolean("faceDetect", state.faceDetect);
                    updateRepeatingRequestLocked();
                    break;
                }
                default:
                    break;
            }
            if (needsRestart) {
                startStream(state.cameraId, state.width, state.height, state.fps);
            }
        }
    }

    private void triggerTapFocusLocked(float nx, float ny) {
        if (activeCharacteristics == null || captureSession == null || requestBuilder == null) return;
        Rect aa = activeCharacteristics.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE);
        if (aa == null) return;

        int cx = (int) (nx * aa.width());
        int cy = (int) (ny * aa.height());
        int half = Math.max(40, (int) (aa.width() * 0.08f));
        Rect rect = new Rect(
            Math.max(0, cx - half),
            Math.max(0, cy - half),
            Math.min(aa.width(), cx + half),
            Math.min(aa.height(), cy + half)
        );
        MeteringRectangle[] region = new MeteringRectangle[]{
            new MeteringRectangle(rect, MeteringRectangle.METERING_WEIGHT_MAX)
        };
        state.afMode = "auto";
        applyControlParametersLocked(requestBuilder);

        Integer maxAf = activeCharacteristics.get(CameraCharacteristics.CONTROL_MAX_REGIONS_AF);
        Integer maxAe = activeCharacteristics.get(CameraCharacteristics.CONTROL_MAX_REGIONS_AE);
        if (maxAf != null && maxAf > 0) requestBuilder.set(CaptureRequest.CONTROL_AF_REGIONS, region);
        if (maxAe != null && maxAe > 0) requestBuilder.set(CaptureRequest.CONTROL_AE_REGIONS, region);

        try {
            requestBuilder.set(CaptureRequest.CONTROL_AF_TRIGGER, CameraMetadata.CONTROL_AF_TRIGGER_START);
            captureSession.capture(requestBuilder.build(), null, bgHandler);
            requestBuilder.set(CaptureRequest.CONTROL_AF_TRIGGER, CameraMetadata.CONTROL_AF_TRIGGER_IDLE);
            captureSession.setRepeatingRequest(requestBuilder.build(), null, bgHandler);
        } catch (Throwable ignored) {}
    }

    public void stopStream() {
        synchronized (lock) {
            stopStreamLocked();
        }
    }

    private void stopStreamLocked() {
        sessionGeneration++;
        try { if (captureSession != null) captureSession.stopRepeating(); } catch (Throwable ignored) {}
        try { if (captureSession != null) captureSession.close(); } catch (Throwable ignored) {}
        captureSession = null;
        requestBuilder = null;
        try { if (cameraDevice != null) cameraDevice.close(); } catch (Throwable ignored) {}
        cameraDevice = null;
        if (encoder != null) encoder.stop();
        encoder = null;
        encoderSurface = null;
    }

    private void ensureBgThread() {
        if (bgThread == null) {
            bgThread = new HandlerThread("SamcamCamera2Bg");
            bgThread.start();
            bgHandler = new Handler(bgThread.getLooper());
        }
    }
}
