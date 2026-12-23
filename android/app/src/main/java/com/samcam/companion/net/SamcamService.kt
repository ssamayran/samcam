package com.samcam.companion.net

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.ServiceInfo
import android.os.BatteryManager
import android.os.Binder
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import android.provider.Settings
import android.util.Log
import android.view.Surface
import com.samcam.companion.MainActivity
import com.samcam.companion.camera.Camera2Controller
import com.samcam.companion.media.AudioCaptureEngine
import com.samcam.companion.protocol.WireCodec
import com.samcam.companion.protocol.WireTypes
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import org.json.JSONArray
import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.BufferedOutputStream
import java.io.DataInputStream
import java.io.DataOutputStream
import java.net.InetSocketAddress
import java.net.ServerSocket
import java.net.Socket
import java.security.SecureRandom
import java.util.UUID
import java.util.concurrent.atomic.AtomicBoolean

data class CompanionUiState(
    val serviceRunning: Boolean = false,
    val connected: Boolean = false,
    val connectionMode: String = "Standby", // "USB (ADB)", "Wi-Fi", "Standby"
    val clientHost: String = "",
    val streamingActive: Boolean = false,
    val privacyMuted: Boolean = false,
    val deviceId: String = "",
    val deviceName: String = Build.MODEL,
    val localIp: String = "0.0.0.0",
    val wifiStandard: String = "Wi-Fi",
    val wifiRssi: Int = -50,
    val wifiSpeedMbps: Int = 0,
    val pairPin: String = "000000",
    val qrPayload: String = "",
    val activeResolution: String = "1920x1080",
    val activeFps: Int = 30,
    val activeBitrateKbps: Int = 8000,
    val activeCameraLabel: String = "Rear Main",
    val statusNote: String = "Ready for Windows connection"
)

class SamcamService : Service() {
    companion object {
        private const val TAG = "SamcamService"
        private const val CHANNEL_ID = "samcam_stream_channel"
        private const val NOTIF_ID = 1042
        const val ACTION_START = "com.samcam.companion.START"
        const val ACTION_STOP = "com.samcam.companion.STOP"
    }

    inner class LocalBinder : Binder() {
        fun getService(): SamcamService = this@SamcamService
    }

    private val binder = LocalBinder()
    private val _uiState = MutableStateFlow(CompanionUiState())
    val uiState: StateFlow<CompanionUiState> = _uiState

    private lateinit var prefs: android.content.SharedPreferences
    private lateinit var deviceId: String
    private lateinit var pairSecret: String
    private lateinit var pinCode: String

    private var cameraController: Camera2Controller? = null
    private var audioEngine: AudioCaptureEngine? = null
    private var discoveryManager: DiscoveryManager? = null
    private var wakeLock: PowerManager.WakeLock? = null

    private val serverRunning = AtomicBoolean(false)
    private var serverSocket: ServerSocket? = null
    private var serverThread: Thread? = null
    private var telemetryThread: Thread? = null

    @Volatile
    private var activeClientSocket: Socket? = null
    @Volatile
    private var activeOut: DataOutputStream? = null
    @Volatile
    private var privacyMuted = false

    override fun onBind(intent: Intent?): IBinder = binder

    override fun onCreate() {
        super.onCreate()
        prefs = getSharedPreferences("samcam_companion_prefs", Context.MODE_PRIVATE)
        deviceId = prefs.getString("device_id", null) ?: run {
            val androidId = Settings.Secure.getString(contentResolver, Settings.Secure.ANDROID_ID)
            val id = androidId?.takeIf { it.isNotBlank() } ?: UUID.randomUUID().toString().take(12)
            prefs.edit().putString("device_id", id).apply()
            id
        }
        pairSecret = prefs.getString("pair_secret", null) ?: run {
            val bytes = ByteArray(16)
            SecureRandom().nextBytes(bytes)
            val sec = bytes.joinToString("") { "%02x".format(it) }
            prefs.edit().putString("pair_secret", sec).apply()
            sec
        }
        pinCode = "%06d".format(SecureRandom().nextInt(1_000_000))

        cameraController = Camera2Controller(
            context = this,
            onEncodedVideo = { ptsUs, isKey, isHevc, data ->
                if (privacyMuted) return@Camera2Controller
                val out = activeOut ?: return@Camera2Controller
                try {
                    WireCodec.writeVideoPacket(
                        out, ptsUs, isKey, isHevc,
                        cameraController?.state?.width ?: 1920,
                        cameraController?.state?.height ?: 1080,
                        data
                    )
                } catch (_: Exception) {
                    closeActiveClient()
                }
            },
            onSegMask = { ptsUs, mw, mh, mask ->
                if (privacyMuted) return@Camera2Controller
                val out = activeOut ?: return@Camera2Controller
                try {
                    WireCodec.writeSegMaskPacket(out, ptsUs, mw, mh, mask)
                } catch (_: Exception) {
                }
            },
            onError = { code, message ->
                sendTelemetryError(code, message)
                _uiState.value = _uiState.value.copy(statusNote = "$code: $message")
            }
        )

        audioEngine = AudioCaptureEngine { ptsUs, sr, ch, data, len ->
            if (privacyMuted) return@AudioCaptureEngine
            val out = activeOut ?: return@AudioCaptureEngine
            try {
                WireCodec.writeAudioPacket(out, ptsUs, sr, ch, data, len)
            } catch (_: Exception) {
            }
        }

        discoveryManager = DiscoveryManager(this, deviceId, Build.MODEL, pinCode)
        refreshNetworkState()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            stopServiceProperly()
            return START_NOT_STICKY
        }
        startForegroundWithNotification("Ready — Waiting for Windows SAMCAM")
        startServer()
        return START_STICKY
    }

    fun setLocalPreviewSurface(surface: Surface?) {
        cameraController?.setPreviewSurface(surface)
    }

    fun togglePrivacyMute() {
        privacyMuted = !privacyMuted
        audioEngine?.muted = privacyMuted
        _uiState.value = _uiState.value.copy(
            privacyMuted = privacyMuted,
            statusNote = if (privacyMuted) "Camera & mic privacy muted" else "Streaming active"
        )
    }

    fun disconnectClient() {
        closeActiveClient()
        _uiState.value = _uiState.value.copy(statusNote = "Disconnected by user")
    }

    fun stopServiceProperly() {
        closeActiveClient()
        serverRunning.set(false)
        discoveryManager?.stop()
        try { serverSocket?.close() } catch (_: Exception) {}
        serverSocket = null
        try { wakeLock?.let { if (it.isHeld) it.release() } } catch (_: Exception) {}
        _uiState.value = _uiState.value.copy(serviceRunning = false, connected = false, streamingActive = false)
        stopForeground(STOP_FOREGROUND_REMOVE)
        stopSelf()
    }

    fun connectBackToDesktop(host: String, port: Int, token: String) {
        Thread({
            try {
                val wifi = discoveryManager?.getWifiInfo()
                Socket().use { s ->
                    s.connect(InetSocketAddress(host, port), 3500)
                    val out = DataOutputStream(s.getOutputStream())
                    val obj = JSONObject().apply {
                        put("type", "SAMCAM_REVERSE_PAIR")
                        put("token", token)
                        put("deviceId", deviceId)
                        put("deviceName", Build.MODEL)
                        put("manufacturer", Build.MANUFACTURER)
                        put("model", Build.MODEL)
                        put("ip", wifi?.ipAddress ?: "0.0.0.0")
                        put("port", WireTypes.TCP_PORT)
                        put("pairSecret", pairSecret)
                    }.toString().toByteArray(Charsets.UTF_8)
                    out.write(obj)
                    out.flush()
                }
                _uiState.value = _uiState.value.copy(statusNote = "Sent pairing invitation to PC ($host)")
            } catch (e: Exception) {
                _uiState.value = _uiState.value.copy(statusNote = "Failed pairing PC $host: ${e.message}")
            }
        }, "SamcamReversePair").start()
    }

    private fun refreshNetworkState() {
        val wifi = discoveryManager?.getWifiInfo()
        val ip = wifi?.ipAddress ?: "127.0.0.1"
        val qr = "samcam://pair?id=$deviceId&name=${java.net.URLEncoder.encode(Build.MODEL, "UTF-8")}" +
            "&ip=$ip&port=${WireTypes.TCP_PORT}&pin=$pinCode&secret=$pairSecret"
        _uiState.value = _uiState.value.copy(
            deviceId = deviceId,
            deviceName = Build.MODEL,
            localIp = ip,
            wifiStandard = wifi?.wifiStandard ?: "Wi-Fi",
            wifiRssi = wifi?.rssiDbm ?: -50,
            wifiSpeedMbps = wifi?.linkSpeedMbps ?: 0,
            pairPin = pinCode,
            qrPayload = qr
        )
    }

    private fun startServer() {
        if (serverRunning.getAndSet(true)) return
        val pm = getSystemService(Context.POWER_SERVICE) as PowerManager
        wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "SAMCAM:StreamLock").apply {
            acquire(6 * 60 * 60 * 1000L)
        }
        discoveryManager?.start()
        refreshNetworkState()
        _uiState.value = _uiState.value.copy(serviceRunning = true, statusNote = "Listening on USB & Wi-Fi")

        serverThread = Thread({
            try {
                val ss = ServerSocket().apply {
                    reuseAddress = true
                    bind(InetSocketAddress(WireTypes.TCP_PORT))
                }
                serverSocket = ss
                while (serverRunning.get()) {
                    val client = ss.accept()
                    handleClient(client)
                }
            } catch (e: Exception) {
                if (serverRunning.get()) {
                    Log.e(TAG, "Server socket error: ${e.message}")
                }
            }
        }, "SamcamTcpServer").apply { start() }

        telemetryThread = Thread({
            while (serverRunning.get()) {
                try {
                    Thread.sleep(2000)
                    refreshNetworkState()
                    if (activeOut != null) {
                        sendTelemetry()
                    }
                } catch (_: InterruptedException) {
                    break
                } catch (_: Exception) {
                }
            }
        }, "SamcamTelemetry").apply { start() }
    }

    private fun handleClient(socket: Socket) {
        // Close any previous client cleanly before accepting new session
        closeActiveClient()
        try {
            socket.tcpNoDelay = true
            socket.soTimeout = 0
            val input = DataInputStream(BufferedInputStream(socket.getInputStream(), 65536))
            val out = DataOutputStream(BufferedOutputStream(socket.getOutputStream(), 131072))

            val first = WireCodec.readPacket(input)
            if (first.type != WireTypes.HANDSHAKE_REQ) {
                socket.close()
                return
            }

            val reqJson = JSONObject(String(first.payload, Charsets.UTF_8))
            val isUsb = socket.inetAddress.isLoopbackAddress
            val suppliedToken = reqJson.optString("pairToken", "")
            val suppliedPin = reqJson.optString("pin", "")
            val authorized = isUsb || suppliedToken == pairSecret || suppliedPin == pinCode

            val caps = cameraController?.inspectAllCameras().orEmpty()
            val wifi = discoveryManager?.getWifiInfo()
            val respJson = JSONObject().apply {
                put("accepted", authorized)
                put("reason", if (authorized) "OK" else "PAIRING_REQUIRED")
                put("deviceId", deviceId)
                put("deviceName", Build.MODEL)
                put("manufacturer", Build.MANUFACTURER)
                put("model", Build.MODEL)
                put("connectionMode", if (isUsb) "USB" else "Wi-Fi")
                if (authorized) {
                    put("pairSecret", pairSecret)
                }
                put("batteryPct", getBatteryPct())
                put("wifiRssi", wifi?.rssiDbm ?: -50)
                put("wifiSpeedMbps", wifi?.linkSpeedMbps ?: 0)
                put("wifiStandard", wifi?.wifiStandard ?: "Wi-Fi")
                put("cameras", JSONArray().apply { caps.forEach { put(it.toJson()) } })
            }
            WireCodec.writePacket(out, WireTypes.HANDSHAKE_RESP, 0L, respJson.toString().toByteArray(Charsets.UTF_8))
            if (!authorized) {
                socket.close()
                return
            }

            activeClientSocket = socket
            activeOut = out
            val modeLabel = if (isUsb) "USB (ADB)" else "Wi-Fi"
            val hostLabel = socket.inetAddress.hostAddress ?: ""
            _uiState.value = _uiState.value.copy(
                connected = true,
                connectionMode = modeLabel,
                clientHost = hostLabel,
                statusNote = "Connected via $modeLabel"
            )
            updateNotification("Connected via $modeLabel ($hostLabel)")

            // Read command loop
            while (serverRunning.get() && activeClientSocket === socket && !socket.isClosed) {
                val pkt = WireCodec.readPacket(input)
                when (pkt.type) {
                    WireTypes.PING -> {
                        WireCodec.writePacket(out, WireTypes.PONG, pkt.ptsUs, pkt.payload)
                    }
                    WireTypes.CONTROL_CMD -> {
                        val cmd = JSONObject(String(pkt.payload, Charsets.UTF_8))
                        handleControlCommand(cmd)
                    }
                }
            }
        } catch (e: Exception) {
            Log.i(TAG, "Client session ended: ${e.message}")
        } finally {
            closeActiveClient()
        }
    }

    private fun handleControlCommand(cmd: JSONObject) {
        when (cmd.optString("cmd")) {
            "start_stream" -> {
                val camId = cmd.optString("cameraId", cameraController?.state?.cameraId ?: "0")
                val w = cmd.optInt("width", 1920)
                val h = cmd.optInt("height", 1080)
                val fps = cmd.optInt("fps", 30)
                val bitrate = cmd.optInt("bitrateKbps", 8000)
                val hevc = cmd.optBoolean("useHevc", false)
                val audioOn = cmd.optBoolean("audioEnabled", false)
                val ns = cmd.optBoolean("noiseSuppression", true)
                val aec = cmd.optBoolean("echoCancel", true)

                cameraController?.state?.apply {
                    bitrateKbps = bitrate
                    useHevc = hevc
                }
                cameraController?.startStream(camId, w, h, fps)
                if (audioOn) {
                    audioEngine?.start(ns, aec)
                } else {
                    audioEngine?.stop()
                }
                _uiState.value = _uiState.value.copy(
                    streamingActive = true,
                    activeResolution = "${w}x${h}",
                    activeFps = fps,
                    activeBitrateKbps = bitrate,
                    statusNote = "Live streaming ${w}x${h} @ ${fps}fps"
                )
                updateNotification("Live: ${w}x${h} @ ${fps}fps")
            }
            "stop_stream" -> {
                cameraController?.stopStream()
                audioEngine?.stop()
                _uiState.value = _uiState.value.copy(
                    streamingActive = false,
                    statusNote = "Stream paused (connected)"
                )
            }
            "set_audio" -> {
                val enabled = cmd.optBoolean("enabled", false)
                val muted = cmd.optBoolean("muted", false)
                val ns = cmd.optBoolean("noiseSuppression", true)
                val aec = cmd.optBoolean("echoCancel", true)
                if (enabled) {
                    audioEngine?.start(ns, aec)
                    audioEngine?.muted = muted || privacyMuted
                } else {
                    audioEngine?.stop()
                }
            }
            else -> {
                cameraController?.applyControlCommand(cmd)
                val st = cameraController?.state
                if (st != null) {
                    _uiState.value = _uiState.value.copy(
                        activeResolution = "${st.width}x${st.height}",
                        activeFps = st.fps,
                        activeBitrateKbps = st.bitrateKbps
                    )
                }
            }
        }
    }

    private fun closeActiveClient() {
        cameraController?.stopStream()
        audioEngine?.stop()
        activeOut = null
        try { activeClientSocket?.close() } catch (_: Exception) {}
        activeClientSocket = null
        _uiState.value = _uiState.value.copy(
            connected = false,
            streamingActive = false,
            connectionMode = "Standby",
            clientHost = "",
            statusNote = "Waiting for Windows connection"
        )
        if (serverRunning.get()) {
            updateNotification("Ready — Waiting for Windows SAMCAM")
        }
    }

    private fun sendTelemetry() {
        val out = activeOut ?: return
        val wifi = discoveryManager?.getWifiInfo()
        val st = cameraController?.state
        val json = JSONObject().apply {
            put("batteryPct", getBatteryPct())
            put("wifiRssi", wifi?.rssiDbm ?: -50)
            put("wifiSpeedMbps", wifi?.linkSpeedMbps ?: 0)
            put("wifiStandard", wifi?.wifiStandard ?: "Wi-Fi")
            if (st != null) {
                put("cameraId", st.cameraId)
                put("width", st.width)
                put("height", st.height)
                put("fps", st.fps)
                put("bitrateKbps", st.bitrateKbps)
                put("zoom", st.zoom.toDouble())
                put("torch", st.torch)
                put("aeMode", st.aeMode)
                put("afMode", st.afMode)
                put("wbMode", st.wbMode)
            }
        }
        try {
            WireCodec.writePacket(out, WireTypes.TELEMETRY_PUSH, 0L, json.toString().toByteArray(Charsets.UTF_8))
        } catch (_: Exception) {
        }
    }

    private fun sendTelemetryError(code: String, message: String) {
        val out = activeOut ?: return
        val json = JSONObject().apply {
            put("errorCode", code)
            put("errorMessage", message)
        }
        try {
            WireCodec.writePacket(out, WireTypes.TELEMETRY_PUSH, 0L, json.toString().toByteArray(Charsets.UTF_8))
        } catch (_: Exception) {
        }
    }

    private fun getBatteryPct(): Int {
        val bm = registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
        val level = bm?.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) ?: -1
        val scale = bm?.getIntExtra(BatteryManager.EXTRA_SCALE, 100) ?: 100
        return if (level >= 0 && scale > 0) (level * 100) / scale else 100
    }

    private fun startForegroundWithNotification(text: String) {
        val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        val ch = NotificationChannel(CHANNEL_ID, "SAMCAM Streaming Service", NotificationManager.IMPORTANCE_LOW)
        nm.createNotificationChannel(ch)
        val notif = buildNotification(text)
        if (Build.VERSION.SDK_INT >= 34) {
            val hasCam = checkSelfPermission(android.Manifest.permission.CAMERA) == android.content.pm.PackageManager.PERMISSION_GRANTED
            val hasMic = checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) == android.content.pm.PackageManager.PERMISSION_GRANTED
            val fgsType = when {
                hasCam && hasMic -> ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA or ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE
                hasCam -> ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA
                else -> ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC
            }
            try {
                startForeground(NOTIF_ID, notif, fgsType)
            } catch (_: SecurityException) {
                startForeground(NOTIF_ID, notif, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
            }
        } else {
            startForeground(NOTIF_ID, notif)
        }
    }

    private fun updateNotification(text: String) {
        val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        nm.notify(NOTIF_ID, buildNotification(text))
    }

    private fun buildNotification(text: String): Notification {
        val pi = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        )
        return Notification.Builder(this, CHANNEL_ID)
            .setContentTitle("SAMCAM Studio Companion")
            .setContentText(text)
            .setSmallIcon(android.R.drawable.ic_menu_camera)
            .setContentIntent(pi)
            .setOngoing(true)
            .build()
    }

    override fun onDestroy() {
        stopServiceProperly()
        super.onDestroy()
    }
}
