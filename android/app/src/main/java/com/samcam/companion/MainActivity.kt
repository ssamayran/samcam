package com.samcam.companion

import android.Manifest
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.IBinder
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import com.samcam.companion.net.CompanionUiState
import com.samcam.companion.net.SamcamService
import com.samcam.companion.ui.QrScannerView
import com.samcam.companion.ui.QrUtils

class MainActivity : ComponentActivity() {
    private var serviceRef by mutableStateOf<SamcamService?>(null)
    private var bound = false

    private val conn = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName?, binder: IBinder?) {
            serviceRef = (binder as? SamcamService.LocalBinder)?.getService()
            bound = true
        }
        override fun onServiceDisconnected(name: ComponentName?) {
            serviceRef = null
            bound = false
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val hasCamera = ContextCompat.checkSelfPermission(this, Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED
        if (hasCamera) {
            val svcIntent = Intent(this, SamcamService::class.java).apply { action = SamcamService.ACTION_START }
            ContextCompat.startForegroundService(this, svcIntent)
        }
        bindService(Intent(this, SamcamService::class.java), conn, Context.BIND_AUTO_CREATE)

        setContent {
            val svc = serviceRef
            val state by (svc?.uiState?.collectAsState() ?: remember { mutableStateOf(CompanionUiState()) })
            SamcamCompanionScreen(
                state = state,
                onPermissionsGranted = {
                    ContextCompat.startForegroundService(
                        this,
                        Intent(this, SamcamService::class.java).apply { action = SamcamService.ACTION_START }
                    )
                },
                onStartStopService = {
                    if (state.serviceRunning) {
                        svc?.stopServiceProperly()
                    } else {
                        ContextCompat.startForegroundService(
                            this,
                            Intent(this, SamcamService::class.java).apply { action = SamcamService.ACTION_START }
                        )
                    }
                },
                onTogglePrivacy = { svc?.togglePrivacyMute() },
                onDisconnect = { svc?.disconnectClient() },
                onDesktopQrScanned = { raw ->
                    try {
                        val uri = Uri.parse(raw)
                        val host = uri.getQueryParameter("ip") ?: return@SamcamCompanionScreen
                        val port = uri.getQueryParameter("port")?.toIntOrNull() ?: 27186
                        val token = uri.getQueryParameter("token") ?: ""
                        svc?.connectBackToDesktop(host, port, token)
                    } catch (_: Exception) {
                    }
                }
            )
        }
    }

    override fun onDestroy() {
        if (bound) {
            unbindService(conn)
            bound = false
        }
        super.onDestroy()
    }
}

@Composable
private fun SamcamCompanionScreen(
    state: CompanionUiState,
    onPermissionsGranted: () -> Unit,
    onStartStopService: () -> Unit,
    onTogglePrivacy: () -> Unit,
    onDisconnect: () -> Unit,
    onDesktopQrScanned: (String) -> Unit
) {
    val context = LocalContext.current
    val requiredPerms = remember {
        buildList {
            add(Manifest.permission.CAMERA)
            add(Manifest.permission.RECORD_AUDIO)
            if (Build.VERSION.SDK_INT >= 33) add(Manifest.permission.POST_NOTIFICATIONS)
        }.toTypedArray()
    }

    var permsGranted by remember {
        mutableStateOf(requiredPerms.all {
            ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED
        })
    }
    var showScanner by remember { mutableStateOf(false) }

    val launcher = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { result ->
        val granted = requiredPerms.all { result[it] == true || ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED }
        permsGranted = granted
        if (granted) onPermissionsGranted()
    }

    LaunchedEffect(Unit) {
        if (!permsGranted) launcher.launch(requiredPerms)
    }

    val bg = Color(0xFF090A0E)
    val card = Color(0xFF13151D)
    val border = Color(0xFF232735)
    val accent = Color(0xFF38BDF8)
    val liveGreen = Color(0xFF22C55E)
    val amber = Color(0xFFF59E0B)

    if (showScanner) {
        Box(modifier = Modifier.fillMaxSize().background(Color.Black)) {
            QrScannerView { raw ->
                if (raw.startsWith("samcam://")) {
                    showScanner = false
                    onDesktopQrScanned(raw)
                }
            }
            Button(
                onClick = { showScanner = false },
                modifier = Modifier.align(Alignment.BottomCenter).padding(28.dp),
                colors = ButtonDefaults.buttonColors(containerColor = card)
            ) {
                Text("Cancel Scan", color = Color.White)
            }
        }
        return
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(bg)
            .statusBarsPadding()
            .verticalScroll(rememberScrollState())
            .padding(20.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        // Header
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column {
                Text("SAMCAM", color = Color.White, fontSize = 24.sp, fontWeight = FontWeight.Bold, letterSpacing = 2.sp)
                Text("ANDROID STUDIO COMPANION", color = Color(0xFF94A3B8), fontSize = 11.sp, letterSpacing = 1.4.sp)
            }
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .background(if (state.connected) liveGreen.copy(alpha = 0.16f) else card)
                    .border(1.dp, if (state.connected) liveGreen else border, RoundedCornerShape(999.dp))
                    .padding(horizontal = 12.dp, vertical = 6.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .clip(CircleShape)
                            .background(if (state.connected) liveGreen else amber)
                    )
                    Text(
                        text = if (state.connected) state.connectionMode.uppercase() else "STANDBY",
                        color = if (state.connected) liveGreen else Color(0xFFE2E8F0),
                        fontSize = 11.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                }
            }
        }

        if (!permsGranted) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(16.dp))
                    .background(Color(0xFF2A1818))
                    .border(1.dp, Color(0xFFEF4444), RoundedCornerShape(16.dp))
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Text("Camera & Microphone Permission Required", color = Color.White, fontWeight = FontWeight.SemiBold)
                Text("SAMCAM requires camera and audio access to stream to Windows OBS Studio.", color = Color(0xFFCBD5E1), fontSize = 13.sp)
                Button(onClick = { launcher.launch(requiredPerms) }) {
                    Text("Grant Permissions")
                }
            }
        }

        // Live Connection & Stream Card
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(18.dp))
                .background(card)
                .border(1.dp, border, RoundedCornerShape(18.dp))
                .padding(18.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                Column {
                    Text(state.deviceName, color = Color.White, fontSize = 17.sp, fontWeight = FontWeight.SemiBold)
                    Text(state.statusNote, color = Color(0xFF94A3B8), fontSize = 12.sp)
                }
                Icon(
                    imageVector = if (state.connectionMode.startsWith("USB")) Icons.Default.Usb else Icons.Default.Wifi,
                    contentDescription = null,
                    tint = if (state.connected) accent else Color(0xFF64748B),
                    modifier = Modifier.size(28.dp)
                )
            }

            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                MetricTile("VIDEO", if (state.streamingActive) state.activeResolution else "Ready", Modifier.weight(1f))
                MetricTile("FPS", if (state.streamingActive) "${state.activeFps} fps" else "—", Modifier.weight(1f))
                MetricTile("BITRATE", if (state.streamingActive) "${state.activeBitrateKbps / 1000} Mbps" else "—", Modifier.weight(1f))
            }

            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Button(
                    onClick = onTogglePrivacy,
                    modifier = Modifier.weight(1f),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = if (state.privacyMuted) Color(0xFFDC2626) else Color(0xFF1E293B)
                    )
                ) {
                    Icon(if (state.privacyMuted) Icons.Default.VideocamOff else Icons.Default.Videocam, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(6.dp))
                    Text(if (state.privacyMuted) "Unmute Feed" else "Privacy Mute", fontSize = 13.sp)
                }

                if (state.connected) {
                    OutlinedButton(
                        onClick = onDisconnect,
                        modifier = Modifier.weight(1f)
                    ) {
                        Text("Disconnect", color = Color(0xFFF87171), fontSize = 13.sp)
                    }
                } else {
                    OutlinedButton(
                        onClick = onStartStopService,
                        modifier = Modifier.weight(1f)
                    ) {
                        Text(if (state.serviceRunning) "Stop Service" else "Start Service", color = Color.White, fontSize = 13.sp)
                    }
                }
            }
        }

        // Wireless Pairing QR & Network Card
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(18.dp))
                .background(card)
                .border(1.dp, border, RoundedCornerShape(18.dp))
                .padding(18.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                Column {
                    Text("Wireless Studio Pairing", color = Color.White, fontSize = 16.sp, fontWeight = FontWeight.SemiBold)
                    Text("${state.wifiStandard} • ${state.localIp}", color = Color(0xFF94A3B8), fontSize = 12.sp)
                }
                if (state.wifiSpeedMbps > 0) {
                    Text("${state.wifiSpeedMbps} Mbps", color = accent, fontSize = 12.sp, fontWeight = FontWeight.Medium)
                }
            }

            val qrBmp = remember(state.qrPayload) { QrUtils.generateQrBitmap(state.qrPayload, 440) }
            if (qrBmp != null) {
                Box(
                    modifier = Modifier
                        .size(196.dp)
                        .clip(RoundedCornerShape(14.dp))
                        .background(Color.White)
                        .padding(10.dp)
                ) {
                    Image(bitmap = qrBmp.asImageBitmap(), contentDescription = "Pairing QR", modifier = Modifier.fillMaxSize())
                }
            }

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(12.dp))
                    .background(Color(0xFF0D0F15))
                    .padding(horizontal = 16.dp, vertical = 12.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("One-Time Pairing PIN", color = Color(0xFF94A3B8), fontSize = 13.sp)
                Text(state.pairPin, color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace, letterSpacing = 3.sp)
            }

            Button(
                onClick = { showScanner = true },
                modifier = Modifier.fillMaxWidth(),
                colors = ButtonDefaults.buttonColors(containerColor = Color(0xFF1D4ED8))
            ) {
                Icon(Icons.Default.QrCodeScanner, contentDescription = null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(8.dp))
                Text("Scan Windows SAMCAM QR Code")
            }
        }
    }
}

@Composable
private fun MetricTile(label: String, value: String, modifier: Modifier = Modifier) {
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(12.dp))
            .background(Color(0xFF0E1017))
            .padding(12.dp)
    ) {
        Text(label, color = Color(0xFF64748B), fontSize = 10.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 1.sp)
        Spacer(Modifier.height(4.dp))
        Text(value, color = Color.White, fontSize = 14.sp, fontWeight = FontWeight.SemiBold)
    }
}
